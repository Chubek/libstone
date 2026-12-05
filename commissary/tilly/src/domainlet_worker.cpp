/* Internal Linux Domainlet runtime. Use tools/run_domainlet.py for isolation. */
#include "ccamr/ccamr.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

#include <fcntl.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace {

constexpr std::size_t max_input = 1024 * 1024;
constexpr std::size_t max_lua = 64 * 1024;
constexpr std::size_t max_result = 4096;
constexpr unsigned max_calls = 32;
constexpr std::string_view preamble =
    "local tilly = { domainlet = { kernel = { adler32 = __tilly_domainlet_adler32 } } }\n"
    "__tilly_domainlet_adler32 = nil\n";
constexpr auto preamble_lines =
    static_cast<std::size_t>(std::count(preamble.begin(), preamble.end(), '\n'));

struct Fd {
    int value;
    explicit Fd(const char *label) : value(::memfd_create(label, MFD_CLOEXEC)) {
        if (value < 0)
            throw std::system_error(errno, std::generic_category(), "cannot allocate Domainlet IPC buffer");
        if (value <= STDERR_FILENO) {
            // A closed standard descriptor must not become an IPC source for dup2.
            const int replacement = ::fcntl(value, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
            const int error = errno;
            ::close(value);
            if (replacement < 0)
                throw std::system_error(error, std::generic_category(), "cannot move Domainlet IPC buffer");
            value = replacement;
        }
    }
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    ~Fd() { ::close(value); }
};

std::size_t read_some(int fd, std::span<char> buffer, const char *message) {
    ssize_t count;
    do { count = ::read(fd, buffer.data(), buffer.size()); } while (count < 0 && errno == EINTR);
    if (count < 0) throw std::system_error(errno, std::generic_category(), message);
    return static_cast<std::size_t>(count);
}

void write_all(int fd, std::string_view bytes, const char *message) {
    while (!bytes.empty()) {
        const auto count = ::write(fd, bytes.data(), bytes.size());
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) throw std::system_error(errno, std::generic_category(), message);
        if (count == 0) throw std::runtime_error(message);
        bytes.remove_prefix(static_cast<std::size_t>(count));
    }
}

void seek_start(int fd) {
    if (::lseek(fd, 0, SEEK_SET) < 0)
        throw std::system_error(errno, std::generic_category(), "cannot rewind Domainlet IPC");
}

void run_kernel(char *kernel, int input, int output) {
    posix_spawn_file_actions_t actions;
    int error = ::posix_spawn_file_actions_init(&actions);
    if (error)
        throw std::system_error(error, std::generic_category(), "cannot initialize Domainlet kernel launch");
    error = ::posix_spawn_file_actions_adddup2(&actions, input, STDIN_FILENO);
    if (!error) error = ::posix_spawn_file_actions_adddup2(&actions, output, STDOUT_FILENO);
    pid_t pid;
    char *const argv[] = {kernel, nullptr};
    if (!error) error = ::posix_spawn(&pid, kernel, &actions, nullptr, argv, environ);
    ::posix_spawn_file_actions_destroy(&actions);
    if (error)
        throw std::system_error(error, std::generic_category(), "cannot launch Domainlet kernel");

    int status;
    pid_t waited;
    do { waited = ::waitpid(pid, &status, 0); } while (waited < 0 && errno == EINTR);
    if (waited < 0)
        throw std::system_error(errno, std::generic_category(), "cannot wait for Domainlet kernel");
    if (WIFSIGNALED(status))
        throw std::runtime_error("Domainlet kernel terminated by signal " + std::to_string(WTERMSIG(status)));
    if (!WIFEXITED(status))
        throw std::runtime_error("Domainlet kernel did not exit normally");
    const int exit_code = WEXITSTATUS(status);
    if (exit_code != 0)
        throw std::runtime_error("Domainlet kernel exited with status " + std::to_string(exit_code));
}

std::uint32_t adler32_bytes(char *kernel, std::string_view bytes) {
    if (bytes.size() > max_input) throw std::runtime_error("adler32 input exceeds 1 MiB");
    Fd input("domainlet-input");
    Fd output("domainlet-output");
    write_all(input.value, bytes, "cannot write Domainlet kernel input");
    seek_start(input.value);
    run_kernel(kernel, input.value, output.value);

    seek_start(output.value);
    std::array<char, 12> buffer; // Max legal: 10 decimal digits and newline; one byte for overflow.
    std::size_t size = 0;
    while (size < buffer.size()) {
        const auto count = read_some(output.value, std::span(buffer).subspan(size),
                                     "cannot read Domainlet kernel response");
        if (count == 0) break;
        size += count;
    }
    if (size < 2 || size == buffer.size() || buffer[size - 1] != '\n')
        throw std::runtime_error("invalid adler32 response");
    std::uint32_t value = 0;
    const char *last = buffer.data() + size - 1;
    const auto parsed = std::from_chars(buffer.data(), last, value, 10);
    if (parsed.ec != std::errc{} || parsed.ptr != last)
        throw std::runtime_error("invalid adler32 response");
    return value;
}

// CCAMR's native callback is a function pointer with the executing State as context.
class DomainletState final : public ccamr::State {
public:
    DomainletState(const ccamr::StateOptions &options, char *kernel)
        : ccamr::State(options), kernel_(kernel) {
        if (!register_function("__tilly_domainlet_adler32", &adler32))
            throw std::runtime_error("cannot register Domainlet adler32 kernel");
    }

private:
    static ccamr::Value adler32(ccamr::State &state, std::span<const ccamr::Value> args,
                               ccamr::Span) {
        const auto *bytes = args.size() == 1 ? args.front().as_string() : nullptr;
        if (bytes == nullptr) throw std::runtime_error("adler32 expects one byte string");
        auto &domainlet = static_cast<DomainletState &>(state);
        if (domainlet.calls_ == max_calls)
            throw std::runtime_error("Domainlet kernel call limit exceeded");
        ++domainlet.calls_;
        return ccamr::Value(static_cast<std::int64_t>(adler32_bytes(domainlet.kernel_, *bytes)));
    }

    char *const kernel_;
    unsigned calls_ = 0;
};

} // namespace

int main(int argc, char **argv) {
    if (argc != 2 || argv[1][0] != '/') {
        std::cerr << "usage: tilly-domainlet-worker /absolute/path/to/kernel\n";
        return 2;
    }
    try {
        std::string source(preamble);
        std::array<char, 4096> input;
        std::size_t remaining = max_lua;
        while (true) {
            const auto buffer = std::span(input).first(std::min(input.size(), remaining + 1));
            const auto count = read_some(STDIN_FILENO, buffer, "cannot read Domainlet Lua");
            if (count == 0) break;
            if (count > remaining) throw std::runtime_error("Domainlet Lua exceeds 64 KiB");
            source.append(input.data(), count);
            remaining -= count;
        }

        ccamr::StateOptions options{};
        options.limits.instructions = 100000;
        options.heap_budget = 8 * 1024 * 1024;
        DomainletState state(options, argv[1]);
        // Plain CCAMR execution converts returned objects to nil when its VM goes away.
        const auto execution = ccamr::run_retained(state, source);
        const auto &result = execution.value();
        if (result.is_nil()) return 0;
        if (auto str = result.as_string(); str && str->size() > max_result)
            throw std::runtime_error("Domainlet result exceeds 4096 bytes");
        std::string rendered;
        if (!ccamr::value_tostring(result, rendered))
            throw std::runtime_error("Domainlet must return a scalar");
        rendered.push_back('\n');
        write_all(STDOUT_FILENO, rendered, "cannot write Domainlet result");
    } catch (const ccamr::Error &error) {
        const auto &position = error.where().begin;
        std::cerr << "tilly domainlet: ";
        if (position.line > preamble_lines)
            std::cerr << "Lua " << position.line - preamble_lines << ':' << position.column << ": ";
        std::cerr << error.what() << '\n';
        return 1;
    } catch (const std::exception &error) {
        std::cerr << "tilly domainlet: " << error.what() << '\n';
        return 1;
    }
}
