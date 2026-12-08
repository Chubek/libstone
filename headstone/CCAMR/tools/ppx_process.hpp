#pragma once
/// @file ppx_process.hpp
/// @implstring Development-only PPX transport. **This is the only file in the
/// tree that starts a process**, and it is never installed: it lives under
/// `tools/` for the CLI and source-tree hosts that opt into it. It registers the
/// `__ccamr.host.ppx.process` multi seam that `ccamr::stdlib::ppx::rewrite`
/// looks for, so the installed header stays free of process APIs.
///
/// One serialized AST in, one serialized AST out. The child is started with
/// `posix_spawnp` and a direct argv (never a shell), its own process group,
/// stdin/stdout/stderr as pipes, and a hard deadline. stdin/stdout/stderr are
/// all bounded; a nonzero exit, a terminating signal or a timeout becomes an
/// explicit `StateError` carrying the exit status and a sanitized stderr
/// excerpt. Every descriptor and the child itself are cleaned up on every path,
/// including exceptions.
#include <ccamr/stdlib_ppx.hpp>

#if defined(__linux__) || defined(__unix__)
#define CCAMR_PPX_PROCESS_AVAILABLE 1
#include <cerrno>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>

extern char** environ;
#endif

namespace ccamr_tool {
namespace ppx_process_detail {

#if defined(CCAMR_PPX_PROCESS_AVAILABLE)

using ccamr::ErrorKind;
using ccamr::Span;

/// Ceiling for the stderr excerpt carried in an error message.
inline constexpr std::size_t kStderrLimit = 64u * 1024u;
/// Hard wall-clock deadline for one transform.
inline constexpr auto kTimeout = std::chrono::seconds(5);

[[noreturn]] inline void fail(Span where, const char* message, int error) {
    ccamr::raise(ErrorKind::runtime, where,
                 "ppx.rewrite: " + std::string(message) + ": " +
                     std::error_code(error, std::generic_category()).message());
}

class Fd {
public:
    Fd() = default;
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    ~Fd() { reset(); }

    int get() const noexcept { return fd_; }
    void reset(int fd = -1) noexcept {
        if (fd_ >= 0) ::close(fd_);
        fd_ = fd;
    }

    /// Child descriptors must not alias 0/1/2 before `dup2`, or the action list
    /// could close the descriptor it is about to install.
    void move_above_stdio(Span where) {
        if (fd_ > STDERR_FILENO) return;
        const int duplicate = ::fcntl(fd_, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
        if (duplicate < 0) fail(where, "cannot move child descriptor", errno);
        reset(duplicate);
    }

    void nonblocking(Span where) {
        const int flags = ::fcntl(fd_, F_GETFL);
        if (flags < 0 || ::fcntl(fd_, F_SETFL, flags | O_NONBLOCK) < 0)
            fail(where, "cannot make process transport nonblocking", errno);
    }

private:
    int fd_ = -1;
};

struct SpawnActions {
    explicit SpawnActions(Span where) {
        check(::posix_spawn_file_actions_init(&value), where);
    }
    ~SpawnActions() { ::posix_spawn_file_actions_destroy(&value); }
    SpawnActions(const SpawnActions&) = delete;
    SpawnActions& operator=(const SpawnActions&) = delete;

    static void check(int error, Span where) {
        if (error != 0) fail(where, "cannot configure child descriptors", error);
    }

    posix_spawn_file_actions_t value{};
};

struct SpawnAttributes {
    explicit SpawnAttributes(Span where) {
        check(::posix_spawnattr_init(&value), where);
    }
    ~SpawnAttributes() { ::posix_spawnattr_destroy(&value); }
    SpawnAttributes(const SpawnAttributes&) = delete;
    SpawnAttributes& operator=(const SpawnAttributes&) = delete;

    static void check(int error, Span where) {
        if (error != 0) fail(where, "cannot configure child process", error);
    }

    posix_spawnattr_t value{};
};

/// Owns the child until it is reaped. The destructor kills the whole process
/// group and then the leader, and reaps it, so no child or zombie survives any
/// exit path. The leader stays unreaped until after the kill, so its process ID
/// cannot be reused as the ID of an unrelated process or group.
class Child {
public:
    explicit Child(pid_t pid) noexcept : pid_(pid) {}
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;
    ~Child() {
        ::kill(-pid_, SIGKILL);
        ::kill(pid_, SIGKILL);
        while (::waitpid(pid_, nullptr, 0) < 0 && errno == EINTR) {}
    }

    /// Non-blocking exit check. Returns false while the child runs; otherwise
    /// reports exactly one of `code` (normal exit) or `signal`.
    bool poll_exit(int& code, int& signal, Span where) const {
        siginfo_t status{};
        if (::waitid(P_PID, static_cast<id_t>(pid_), &status, WEXITED | WNOHANG | WNOWAIT) < 0) {
            if (errno == EINTR) return false;
            fail(where, "cannot inspect child process", errno);
        }
        if (status.si_pid == 0) return false;
        if (status.si_code == CLD_EXITED) {
            code = status.si_status;
        } else {
            signal = status.si_status;
        }
        return true;
    }

private:
    pid_t pid_;
};

/// Reads until EOF, EAGAIN or the byte ceiling. Never blocks.
inline void drain(Fd& fd, std::string& out, std::size_t limit, Span where,
                  const char* what) {
    char buffer[4096];
    while (fd.get() >= 0) {
        const std::size_t room = limit - out.size();
        const std::size_t chunk = room < sizeof buffer ? room + 1 : sizeof buffer;
        const auto count = ::read(fd.get(), buffer, chunk);
        if (count > 0) {
            const auto received = static_cast<std::size_t>(count);
            if (received > room)
                ccamr::raise(ErrorKind::limit, where,
                             std::string("ppx.rewrite: ") + what + " byte limit exceeded");
            out.append(buffer, received);
            continue;
        }
        if (count == 0) {
            fd.reset();
            return;
        }
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) return;
        fail(where, "cannot read child output", errno);
    }
}

/// One-line, bounded, printable rendering of the child's stderr.
inline std::string excerpt(const std::string& diagnostics) {
    std::string out;
    out.reserve(std::min(diagnostics.size(), std::size_t{512}));
    for (char raw : diagnostics) {
        if (out.size() >= 512) break;
        const unsigned char c = static_cast<unsigned char>(raw);
        out.push_back(c >= 0x20 && c < 0x7f ? static_cast<char>(c) : ' ');
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

/// Suffix appended to a failure message: empty when the child said nothing.
inline std::string describe(const std::string& diagnostics) {
    const std::string text = excerpt(diagnostics);
    if (text.empty()) return {};
    return " (stderr: " + text + ")";
}

inline ccamr::ValueList run(ccamr::State& state, std::span<const ccamr::Value> args,
                            Span where) {
    namespace ppx = ccamr::stdlib::ppx;
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;
    constexpr std::string_view name = "ppx.rewrite";

    // Defense in depth: the library already checked, but the adapter is also
    // callable directly and must never spawn without the capability.
    ccamr::stdlib::require_process(state, where, name);
    const auto& input = ppx::detail::string_arg(args, 0, where, name);
    const std::size_t limit = ppx::detail::transfer_limit(state);
    ppx::detail::check_size(input.size(), limit, where, name);
    ppx::detail::validate_argv(state, args, where);

    std::vector<char*> argv;
    argv.reserve(args.size());
    for (std::size_t i = 1; i < args.size(); ++i)
        argv.push_back(const_cast<char*>(args[i].as_string()->c_str()));
    argv.push_back(nullptr);

    // A socket for stdin lets send() suppress SIGPIPE for this write only.
    // The parent's nonblocking endpoints are distinct from the child's.
    Fd stdin_writer, stdin_reader, stdout_reader, stdout_writer, stderr_reader, stderr_writer;
    int fds[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) < 0)
        fail(where, "cannot open child stdin", errno);
    stdin_writer.reset(fds[0]);
    stdin_reader.reset(fds[1]);
    if (::pipe2(fds, O_CLOEXEC) < 0) fail(where, "cannot open child stdout", errno);
    stdout_reader.reset(fds[0]);
    stdout_writer.reset(fds[1]);
    if (::pipe2(fds, O_CLOEXEC) < 0) fail(where, "cannot open child stderr", errno);
    stderr_reader.reset(fds[0]);
    stderr_writer.reset(fds[1]);
    for (Fd* fd : {&stdin_writer, &stdin_reader, &stdout_reader, &stdout_writer, &stderr_reader,
                   &stderr_writer})
        fd->move_above_stdio(where);
    stdin_writer.nonblocking(where);
    stdout_reader.nonblocking(where);
    stderr_reader.nonblocking(where);

    SpawnActions actions(where);
    SpawnActions::check(
        ::posix_spawn_file_actions_adddup2(&actions.value, stdin_reader.get(), STDIN_FILENO),
        where);
    SpawnActions::check(
        ::posix_spawn_file_actions_adddup2(&actions.value, stdout_writer.get(), STDOUT_FILENO),
        where);
    SpawnActions::check(
        ::posix_spawn_file_actions_adddup2(&actions.value, stderr_writer.get(), STDERR_FILENO),
        where);
#if defined(__GLIBC__) && defined(__USE_GNU)
#if __GLIBC_PREREQ(2, 34)
    SpawnActions::check(
        ::posix_spawn_file_actions_addclosefrom_np(&actions.value, STDERR_FILENO + 1), where);
#endif
#endif
    SpawnAttributes attributes(where);
    SpawnAttributes::check(::posix_spawnattr_setpgroup(&attributes.value, 0), where);
    SpawnAttributes::check(::posix_spawnattr_setflags(&attributes.value, POSIX_SPAWN_SETPGROUP),
                           where);

    const auto deadline = Clock::now() + kTimeout;
    pid_t pid = 0;
    const int error = ::posix_spawnp(&pid, argv.front(), &actions.value, &attributes.value,
                                     argv.data(), ::environ);
    if (error != 0) fail(where, "cannot start child process", error);
    const Child child(pid);
    // Only the child holds the far ends now.
    stdin_reader.reset();
    stdout_writer.reset();
    stderr_writer.reset();

    std::size_t sent = 0;
    std::string output;
    std::string diagnostics;
    bool exited = false;
    int exit_code = 0;
    int term_signal = 0;
    for (;;) {
        if (sent == input.size()) stdin_writer.reset();
        if (!exited) exited = child.poll_exit(exit_code, term_signal, where);
        if (exited) {
            // Whatever the child wrote is already buffered; drain it and stop.
            // Never wait for descendants that might still hold the pipes open.
            drain(stdout_reader, output, limit, where, "child stdout");
            drain(stderr_reader, diagnostics, kStderrLimit, where, "child stderr");
            break;
        }

        const auto remaining = deadline - Clock::now();
        if (remaining <= Clock::duration::zero())
            ccamr::raise(ErrorKind::limit, where,
                         "ppx.rewrite: child process timed out after " +
                             std::to_string(kTimeout.count()) + "s");

        pollfd io[] = {{stdin_writer.get(), POLLOUT, 0},
                       {stdout_reader.get(), POLLIN, 0},
                       {stderr_reader.get(), POLLIN, 0}};
        // Short waits also let us notice an exited leader when descendants are
        // still holding the data channels open.
        const auto delay = std::chrono::ceil<std::chrono::milliseconds>(
            std::min(remaining, Clock::duration(20ms)));
        const int ready = ::poll(io, 3, static_cast<int>(delay.count()));
        if (ready < 0) {
            if (errno == EINTR) continue;
            fail(where, "cannot poll child process", errno);
        }
        if (io[0].revents != 0) {
            const std::size_t chunk = std::min(input.size() - sent, std::size_t{4096});
            const auto count =
                ::send(stdin_writer.get(), input.data() + sent, chunk, MSG_NOSIGNAL);
            if (count > 0) {
                sent += static_cast<std::size_t>(count);
            } else if (count < 0 && errno == EPIPE) {
                stdin_writer.reset();
            } else if (count < 0 && errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
                fail(where, "cannot write child stdin", errno);
            }
        }
        if (io[1].revents != 0) drain(stdout_reader, output, limit, where, "child stdout");
        if (io[2].revents != 0)
            drain(stderr_reader, diagnostics, kStderrLimit, where, "child stderr");
    }

    if (term_signal != 0)
        ccamr::raise(ErrorKind::runtime, where,
                     "ppx.rewrite: child terminated by signal " +
                         std::to_string(term_signal) + describe(diagnostics));
    if (exit_code != 0)
        ccamr::raise(ErrorKind::runtime, where,
                     "ppx.rewrite: child exited with status " + std::to_string(exit_code) +
                         describe(diagnostics));
    if (sent != input.size())
        ccamr::raise(ErrorKind::runtime, where,
                     "ppx.rewrite: child closed stdin before receiving the AST" +
                         describe(diagnostics));
    return {ccamr::Value(std::move(output))};
}

#endif  // CCAMR_PPX_PROCESS_AVAILABLE

}  // namespace ppx_process_detail

/// Installs the CLI adapter without changing the state's capabilities. The
/// `process` capability still gates every call. Returns false when the platform
/// has no adapter or the state already has one.
inline bool install_ppx_process(ccamr::State& state) {
#if defined(CCAMR_PPX_PROCESS_AVAILABLE)
    return state.register_multi_function(ccamr::stdlib::ppx::kProcess,
                                         ppx_process_detail::run);
#else
    (void)state;
    return false;
#endif
}

}  // namespace ccamr_tool
