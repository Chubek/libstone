#include "archvirt.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

constexpr size_t guest_limit = 16 * 1024 * 1024;
constexpr size_t input_limit = 1024 * 1024;
constexpr size_t serial_limit = 64 * 1024;
using Clock = std::chrono::steady_clock;

struct Fd {
    int value;
    explicit Fd(int fd) noexcept : value(fd) {}
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    Fd(Fd&& f) noexcept : value(f.value) { f.value = -1; }
    ~Fd() { close(); }
    void close() noexcept { if (value >= 0) { ::close(value); value = -1; } }
};

[[noreturn]] void fail(const char* operation) {
    throw std::system_error(errno, std::generic_category(), operation);
}

void write_all(int fd, const void* input, size_t size) {
    const auto* data = static_cast<const char*>(input);
    while (size) {
        const auto n = ::write(fd, data, size);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) fail("write");
        if (n == 0) throw std::runtime_error("short write");
        data += n;
        size -= static_cast<size_t>(n);
    }
}

Fd stage(const std::string& path, const char* name, size_t limit, bool allow_empty) {
    Fd source(open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    if (source.value < 0) fail("open input file (symlinks are not accepted)");
    struct stat status{};
    if (fstat(source.value, &status) < 0) fail("stat input");
    if (!S_ISREG(status.st_mode) || status.st_size < 0 ||
        static_cast<uintmax_t>(status.st_size) > limit)
        throw std::runtime_error("input must be a regular file within the size limit: " + path);
    Fd sink(memfd_create(name, MFD_ALLOW_SEALING | MFD_CLOEXEC));
    if (sink.value < 0) fail("create private guest input");
    std::array<char, 8192> block{};
    size_t total = 0;
    for (;;) {
        const auto n = ::read(source.value, block.data(), block.size());
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) fail("read input");
        if (!n) break;
        if (static_cast<size_t>(n) > limit - total)
            throw std::runtime_error("input exceeds size limit: " + path);
        write_all(sink.value, block.data(), static_cast<size_t>(n));
        total += static_cast<size_t>(n);
    }
    if (total == 0 && !allow_empty) throw std::runtime_error("empty guest ELF");
    if (fcntl(sink.value, F_ADD_SEALS,
              F_SEAL_WRITE | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL) < 0)
        fail("seal private guest input");
    return sink;
}

struct Options {
    std::string kernel;
    std::optional<std::string> input;
    uint64_t memory = 64;
    uint64_t milliseconds = 5000;
};
uint64_t number(std::string_view text, uint64_t low, uint64_t high) {
    uint64_t value = 0;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || end != text.data() + text.size() || value < low || value > high)
        throw std::runtime_error("out-of-range numeric option: " + std::string(text));
    return value;
}
Options args(int argc, char** argv) {
    if (argc < 3 || std::string_view(argv[1]) != "run" || std::string_view(argv[2]).starts_with("-"))
        throw std::runtime_error("expected run GUEST.elf");
    Options o;
    o.kernel = argv[2];
    bool memory_seen = false, time_seen = false;
    for (int i = 3; i < argc; ++i) {
        const std::string_view key = argv[i];
        const auto next = [&]() -> std::string_view {
            if (++i == argc) throw std::runtime_error("missing option value");
            return argv[i];
        };
        if (key == "--input" && !o.input) o.input = next();
        else if (key == "--memory-mib" && !memory_seen) {
            memory_seen = true;
            o.memory = number(next(), 40, 1024);
        } else if (key == "--timeout-ms" && !time_seen) {
            time_seen = true;
            o.milliseconds = number(next(), 1, 300000);
        } else {
            throw std::runtime_error("unknown or duplicate option: " + std::string(key));
        }
    }
    return o;
}

void quarantine_fds(int kernel, int input, int channel) {
    // Replace conventional streams (including the terminal input) and close
    // extra descriptors supplied by the invoking process. Never give the
    // guest a host terminal, file bridge, disk, or networking callback.
    Fd null(open("/dev/null", O_RDWR | O_CLOEXEC));
    if (null.value < 0) fail("open /dev/null");
    for (int i = 0; i != 3; ++i) if (null.value != i && dup2(null.value, i) < 0) fail("redirect worker stdio");
    if (null.value < 3) null.value = -1; // The original stream may have been closed.
    null.close();

    auto* directory = opendir("/proc/self/fd");
    if (!directory) fail("enumerate worker descriptors");
    const auto fd = dirfd(directory);
    for (;;) {
        errno = 0;
        auto* entry = readdir(directory);
        if (!entry) {
            const int error = errno;
            closedir(directory);
            if (error) throw std::system_error(error, std::generic_category(), "list worker descriptors");
            break;
        }
        const std::string_view name = entry->d_name;
        int n = -1;
        const auto [end, err] = std::from_chars(name.data(), name.data() + name.size(), n);
        if (err == std::errc{} && end == name.data() + name.size() && n >= 3 &&
            n != kernel && n != input && n != channel && n != fd) ::close(n);
    }
}

struct Console {
    std::array<uint8_t, serial_limit> bytes{};
    size_t count = 0;
    bool overflow = false;
};
uint8_t serial(void* data, int writing, uint8_t byte) {
    auto& output = *static_cast<Console*>(data);
    if (!writing) return 0; // No host stdin or serial input forwarding.
    if (output.count >= output.bytes.size()) output.overflow = true;
    else output.bytes[output.count++] = byte;
    return 0;
}

void invoke(int kernel, int input, const Options& opts, Console& console) {
    const auto path_to = [](int fd) { return "/proc/self/fd/" + std::to_string(fd); };
    const auto kernel_path = path_to(kernel);
    const auto input_path = input >= 0 ? path_to(input) : std::string{};
    ArchVirtConfig config{};
    config.struct_size = sizeof(config);
    config.machine = "x86_64";
    config.backend = "kvm";  // Never "auto"; absence of KVM is a hard failure.
    config.kernel_path = kernel_path.c_str();
    config.image_path = input >= 0 ? input_path.c_str() : nullptr;
    config.memory_mb = opts.memory;
    // The ArchVirt DomIOS direct-boot ABI is emitted regardless of these
    // flags. Zero opts out of bundled Domix and host-side firmware Lua.
    config.flags = 0;

    auto* v = archvirt_create();
    if (!v) throw std::runtime_error("cannot allocate ArchVirt handle");
    struct Handle {
        void* v;
        ~Handle() { archvirt_destroy(v); }
    } handle{v};
    const auto check = [v](int status, const char* operation) {
        if (status != 0) throw std::runtime_error(std::string(operation) + ": " + archvirt_last_error(v));
    };
    check(archvirt_set_serial(v, serial, &console), "ArchVirt serial setup failed");
    check(archvirt_initialize(v, &config), "ArchVirt native KVM initialization failed");
    check(archvirt_start(v), "ArchVirt start failed");
    check(archvirt_wait(v), "ArchVirt execution failed");
    if (console.overflow) throw std::runtime_error("guest serial output exceeds 64 KiB");
}

[[noreturn]] void worker(int channel, int kernel, int input, const Options& opts, pid_t parent) {
    try {
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) < 0) fail("worker parent-death signal");
        if (getppid() != parent) _exit(1);
        if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) < 0) fail("worker no-new-privileges");
        const rlimit no_core{0, 0};
        if (setrlimit(RLIMIT_CORE, &no_core) < 0) fail("worker core limit");
        if (clearenv() != 0) fail("clear worker environment");
        if (chdir("/") < 0) fail("reset worker directory");
        quarantine_fds(kernel, input, channel);

        Console output;
        invoke(kernel, input, opts, output);
        const char success = 'O';
        write_all(channel, &success, 1);
        write_all(channel, output.bytes.data(), output.count);
    } catch (const std::exception& e) {
        // Child's channel is distinct from its standard streams. Status is
        // host-generated; guest serial bytes never control the framing.
        try {
            const char failure = 'E';
            write_all(channel, &failure, 1);
            const std::string_view what(e.what());
            write_all(channel, what.data(), std::min(what.size(), serial_limit));
        } catch (...) {
            _exit(1);
        }
    } catch (...) {
        _exit(1);
    }
    _exit(0);
}

struct Child {
    pid_t pid;
    ~Child() {
        if (pid > 0) {
            kill(pid, SIGKILL);
            while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
        }
    }
    int reap() {
        if (pid <= 0) return 0;
        int status = 0;
        pid_t ret;
        do { ret = waitpid(pid, &status, WNOHANG); }
        while (ret < 0 && errno == EINTR);
        if (ret < 0) fail("wait for VM worker");
        if (!ret) return -1;
        pid = -1;
        return status;
    }
};

struct Timeout {};
std::string capture(int fd, Child& child, Clock::time_point deadline) {
    std::string packet;
    std::array<char, 8192> block{};
    for (;;) {
        const auto now = Clock::now();
        if (now >= deadline) throw Timeout{};
        const auto ms = std::chrono::ceil<std::chrono::milliseconds>(deadline - now).count();
        pollfd pipe{fd, POLLIN, 0};
        const auto ready = poll(&pipe, 1, static_cast<int>(ms));
        if (ready < 0 && errno == EINTR) continue;
        if (ready < 0) fail("poll VM worker");
        if (!ready) throw Timeout{};
        if (pipe.revents & (POLLERR | POLLNVAL)) throw std::runtime_error("VM launch channel failed");
        const auto len = ::read(fd, block.data(), block.size());
        if (len < 0 && errno == EINTR) continue;
        if (len < 0) fail("read VM worker");
        if (len == 0) break;
        if (static_cast<size_t>(len) > serial_limit + 1 - packet.size())
            throw std::runtime_error("invalid VM worker output");
        packet.append(block.data(), static_cast<size_t>(len));
    }
    // EOF can race the final transition to zombie. Keep the same deadline
    // while waiting for the worker rather than doing an unbounded join here.
    int status;
    while ((status = child.reap()) < 0) {
        if (Clock::now() >= deadline) throw Timeout{};
        (void)poll(nullptr, 0, 1);
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || packet.empty())
        throw std::runtime_error("VM worker terminated unexpectedly");
    return packet;
}

void escaped(std::ostream& out, std::string_view text) {
    constexpr char digits[] = "0123456789abcdef";
    for (const unsigned char c : text) {
        if (c == '\\') out << "\\\\";
        else if (c == '\n' || c == '\t' || (c >= 32 && c <= 126)) out << static_cast<char>(c);
        else out << "\\x" << digits[c >> 4] << digits[c & 15];
    }
}

void preserve_stdio() {
    // Reserve standard descriptor numbers before opening guest files or
    // pipes, so closing a conventional stream cannot alias a protected FD.
    for (int i = 0; i != 3; ++i) {
        if (fcntl(i, F_GETFD) != -1) continue;
        if (errno != EBADF) fail("inspect standard descriptor");
        Fd null(open("/dev/null", O_RDWR));
        if (null.value < 0) fail("reserve standard descriptor");
        if (null.value == i) null.value = -1;
        else if (dup2(null.value, i) < 0) fail("reserve standard descriptor");
    }
}

int run(const Options& opts) {
    preserve_stdio();
    const auto kernel = stage(opts.kernel, "tilly-guest-elf", guest_limit, false);
    std::optional<Fd> input;
    if (opts.input) input.emplace(stage(*opts.input, "tilly-guest-input", input_limit, true));
    int endpoints[2];
    if (pipe2(endpoints, O_CLOEXEC) < 0) fail("open VM worker channel");
    Fd inbound(endpoints[0]), outbound(endpoints[1]);
    const auto deadline = Clock::now() + std::chrono::milliseconds(opts.milliseconds);
    const auto parent = getpid();
    Child child{fork()};
    if (child.pid < 0) fail("fork VM worker");
    if (child.pid == 0) {
        inbound.close();
        worker(outbound.value, kernel.value, input ? input->value : -1, opts, parent);
    }
    outbound.close();
    const auto result = capture(inbound.value, child, deadline);
    if (result.front() == 'E') {
        std::cerr << "tilly-vm: ";
        escaped(std::cerr, std::string_view(result).substr(1));
        std::cerr << '\n';
        return 1;
    }
    if (result.front() != 'O') throw std::runtime_error("invalid VM worker response");
    escaped(std::cout, std::string_view(result).substr(1));
    std::cout.flush();
    return std::cout ? 0 : 1;
}

void usage(std::ostream& out) {
    out << "usage: tilly-vm run GUEST.elf [--input FILE] [--memory-mib 40..1024]"
           " [--timeout-ms 1..300000]\n";
}
} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") { usage(std::cout); return 0; }
    try {
        return run(args(argc, argv));
    } catch (const Timeout&) {
        std::cerr << "tilly-vm: guest exceeded the wall-clock timeout\n";
        return 124;
    } catch (const std::exception& e) {
        std::cerr << "tilly-vm: ";
        escaped(std::cerr, e.what());
        std::cerr << '\n';
        return 1;
    }
}
