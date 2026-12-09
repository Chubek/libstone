#include "meta.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fcntl.h>
#include <nlohmann/json.hpp>
#include <signal.h>
#include <spawn.h>
#include <stdexcept>
#include <string_view>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>
#if defined(__i386__) || defined(__x86_64__)
#include <cpuid.h>
#endif

extern char **environ;

namespace tilly_meta {
namespace {
using ccamr::Value;
using View = std::string_view;
using Json = nlohmann::json;

constexpr std::array<View, 17> builtins = {
    "OS", "Arch", "UID", "GID", "UUID", "ExitStat", "PWD", "ARGV", "ARGC",
    "Env", "Shell", "Home", "CPUID", "FD", "FileName", "DirName", "Time",
};
constexpr const char *shell_path = "/bin/sh";
constexpr size_t max_definitions = 256;
constexpr size_t max_script = 64 * 1024;
thread_local State *active_state = nullptr;

View trimmed(View value) {
    constexpr View whitespace = " \t\r\n\v\f";
    const auto first = value.find_first_not_of(whitespace);
    return first == View::npos ? View{} : value.substr(first, value.find_last_not_of(whitespace) - first + 1);
}

bool initial(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool name_char(char c) { return initial(c) || (c >= '0' && c <= '9'); }

[[noreturn]] void reject(const char *why) { throw std::runtime_error(why); }

[[noreturn]] void sysfail(const char *operation, int code = errno) {
    throw std::system_error(code, std::generic_category(), operation);
}

std::string delimited(View &src, bool shell) {
    const char delimiter = src.front();
    std::string result;
    for (size_t i = 1; i < src.size(); ++i) {
        char c = src[i];
        if (c == delimiter) {
            src.remove_prefix(i + 1);
            return result;
        }
        if (c == '\\' && i + 1 < src.size()) {
            const char next = src[++i];
            if (next != delimiter && (shell || next != '\\')) result.push_back(c);
            c = next;
        }
        result.push_back(c);
    }
    reject("unterminated quoted meta value");
}

std::string literal(View input) {
    input = trimmed(input);
    if (!input.empty() && (input.front() == '"' || input.front() == '\'')) {
        auto result = delimited(input, false);
        if (!trimmed(input).empty()) reject("unexpected text after quoted meta value");
        return result;
    }
    std::string result;
    for (size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '\\' && i + 1 < input.size() &&
            (input[i + 1] == '}' || input[i + 1] == '\\')) ++i;
        result.push_back(input[i]);
    }
    return result;
}

class Fd {
public:
    explicit Fd(int fd = -1) : fd_(fd) {}
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    ~Fd() { reset(); }
    int get() const { return fd_; }
    void reset(int next = -1) {
        if (fd_ >= 0) close(fd_);
        fd_ = next;
    }
private:
    int fd_;
};

void close_on_exec(int fd) {
    if (fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) sysfail("meta capture fcntl");
}

class Actions {
public:
    Actions() { check(posix_spawn_file_actions_init(&actions)); }
    ~Actions() { posix_spawn_file_actions_destroy(&actions); }
    static void check(int code) { if (code) sysfail("meta capture spawn actions", code); }
    posix_spawn_file_actions_t actions;
};

int wait_for(pid_t child) {
    int status;
    while (waitpid(child, &status, 0) == -1) if (errno != EINTR) sysfail("meta waitpid");
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    reject("unexpected meta shell status");
}

std::string read_bounded(int fd, size_t limit) {
    std::string result;
    std::array<char, 8192> buffer;
    for (;;) {
        const auto count = read(fd, buffer.data(), buffer.size());
        if (count < 0) {
            if (errno == EINTR) continue;
            sysfail("meta capture read");
        }
        if (count == 0) return result;
        if (static_cast<size_t>(count) > limit - result.size())
            reject("meta capture byte limit exceeded");
        result.append(buffer.data(), static_cast<size_t>(count));
    }
}

std::string capture(const std::string &text, int target, const std::string &path,
                    size_t limit, int &exit_status) {
    Fd reader, writer;
    Actions spawn;
    if (path.empty()) {
        int fds[2];
        if (pipe(fds) < 0) sysfail("meta capture pipe");
        reader.reset(fds[0]);
        writer.reset(fds[1]);
        close_on_exec(reader.get());
        close_on_exec(writer.get());
        if (writer.get() == target || writer.get() == STDIN_FILENO) {
            const int copy = fcntl(writer.get(), F_DUPFD_CLOEXEC, 3);
            if (copy < 0) sysfail("meta capture duplicate pipe");
            writer.reset(copy);
        }
        Actions::check(posix_spawn_file_actions_addclose(&spawn.actions, reader.get()));
        Actions::check(posix_spawn_file_actions_adddup2(&spawn.actions, writer.get(), target));
        Actions::check(posix_spawn_file_actions_addclose(&spawn.actions, writer.get()));
    }
    Actions::check(posix_spawn_file_actions_addopen(&spawn.actions, STDIN_FILENO,
                                                     "/dev/null", O_RDONLY, 0));
    char *args[] = {const_cast<char *>(shell_path), const_cast<char *>("-c"),
                    const_cast<char *>(text.c_str()), nullptr};
    pid_t pid;
    const int error = posix_spawn(&pid, shell_path, &spawn.actions, nullptr, args, environ);
    if (error) sysfail("meta shell spawn", error);
    writer.reset();

    std::string output;
    if (path.empty()) {
        try {
            output = read_bounded(reader.get(), limit);
        } catch (...) {
            reader.reset();
            kill(pid, SIGKILL);
            (void)wait_for(pid);
            throw;
        }
        exit_status = wait_for(pid);
    } else {
        exit_status = wait_for(pid);
        Fd source(open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC));
        if (source.get() < 0) sysfail("meta Path sink open");
        struct stat info {};
        if (fstat(source.get(), &info) < 0) sysfail("meta Path sink stat");
        if (!S_ISREG(info.st_mode)) reject("meta Path sink must be a regular file");
        output = read_bounded(source.get(), limit);
    }
    while (!output.empty() && output.back() == '\n') output.pop_back();
    return output;
}

std::string uuid_v4() {
    Fd entropy(open("/dev/urandom", O_RDONLY | O_CLOEXEC));
    if (entropy.get() < 0) sysfail("meta UUID entropy");
    std::array<unsigned char, 16> bytes;
    for (size_t offset = 0; offset < bytes.size();) {
        auto count = read(entropy.get(), bytes.data() + offset, bytes.size() - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) sysfail("meta UUID read");
        if (count == 0) reject("meta UUID entropy ended");
        offset += static_cast<size_t>(count);
    }
    bytes[6] = (bytes[6] & 15) | 0x40;
    bytes[8] = (bytes[8] & 63) | 0x80;
    constexpr char hex[] = "0123456789abcdef";
    std::string uuid;
    for (size_t i = 0; i < bytes.size(); ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) uuid.push_back('-');
        uuid.push_back(hex[bytes[i] >> 4]);
        uuid.push_back(hex[bytes[i] & 15]);
    }
    return uuid;
}

int64_t cpu_signature() {
#if defined(__i386__) || defined(__x86_64__)
    unsigned a, b, c, d;
    if (__get_cpuid(1, &a, &b, &c, &d)) return a;
#endif
    return -1;
}

std::string getenv_text(const char *name) {
    const char *value = std::getenv(name);
    return value ? value : "";
}

std::string dump(const Json &value) {
    return value.dump(-1, ' ', false, Json::error_handler_t::replace);
}
}

Active::Active(State &state) : previous_(active_state) { active_state = &state; }
Active::~Active() { active_state = previous_; }
State &active() {
    if (!active_state) reject("no active meta state");
    return *active_state;
}
void record_exit_status(int status) {
    if (active_state) active_state->exit_status = status;
}

State::State(const tilly_run_options_t &run, View source, size_t limit)
    : run_(run), source_(source), limit_(limit) {}

void State::declare(View raw) {
    if (declarations_.size() == max_definitions) reject("meta definition limit exceeded");
    raw = trimmed(raw);
    if (raw.empty() || raw.front() != '$') reject("expected $Name in meta declaration");
    raw.remove_prefix(1);
    if (raw.empty() || !initial(raw.front())) reject("invalid meta variable name");
    size_t name_end = 1;
    while (name_end < raw.size() && name_char(raw[name_end])) ++name_end;
    if (name_end > 64) reject("meta variable name too long");
    Declaration decl;
    decl.name = raw.substr(0, name_end);
    if (std::find(builtins.begin(), builtins.end(), decl.name) != builtins.end())
        reject("cannot redefine built-in Meta variable");
    if (values_.contains(decl.name)) reject("duplicate meta variable");
    raw = trimmed(raw.substr(name_end));
    if (raw.empty() || raw.front() != '=') reject("expected = in meta declaration");
    raw = trimmed(raw.substr(1));
    if (!raw.empty() && raw.front() == '`') {
        decl.shell = true;
        decl.text = delimited(raw, true);
        if (decl.text.size() > max_script) reject("meta shell fragment too long");
        raw = trimmed(raw);
        if (!raw.empty()) {
            if (!raw.starts_with(",")) reject("expected , sink= after shell fragment");
            raw = trimmed(raw.substr(1));
            if (!raw.starts_with("sink")) reject("expected sink=");
            raw = trimmed(raw.substr(4));
            if (!raw.starts_with("=")) reject("expected sink=");
            raw = trimmed(raw.substr(1));
            if (raw == "STDOUT") {
                decl.fd = STDOUT_FILENO;
            } else if (raw.starts_with("FD[") && raw.ends_with("]")) {
                auto number = trimmed(raw.substr(3, raw.size() - 4));
                if (number.empty()) reject("expected meta sink FD in 1..255");
                const auto parsed = std::from_chars(number.data(), number.data() + number.size(), decl.fd);
                if (parsed.ec != std::errc{} || parsed.ptr != number.data() + number.size() ||
                    decl.fd < 1 || decl.fd > 255) reject("expected meta sink FD in 1..255");
            } else if (raw.starts_with("Path[") && raw.ends_with("]")) {
                decl.path = literal(raw.substr(5, raw.size() - 6));
                if (decl.path.empty()) reject("empty meta Path sink");
            } else reject("unknown meta sink; use STDOUT, FD[n], or Path[path]");
        }
    } else {
        decl.text = literal(raw);
        if (decl.text.size() > limit_) reject("meta literal byte limit exceeded");
    }
    values_.emplace(decl.name, std::string{});
    declarations_.push_back(std::move(decl));
}

std::string State::names() const {
    std::string result;
    for (auto name : builtins) {
        if (!result.empty()) result += ',';
        result += name;
    }
    for (const auto &decl : declarations_) result += "," + decl.name;
    return result;
}

void State::start() {
    if (run_.mode != TILLY_MODE_RUN && run_.mode != TILLY_MODE_DAEMON)
        reject("meta declarations cannot execute in this mode");
    if (started_) reject("meta declarations already initialized");
    started_ = true;
    size_t remaining = limit_;
    for (const auto &decl : declarations_) {
        try {
            auto value = decl.shell ? capture(decl.text, decl.fd, decl.path, remaining, exit_status)
                                    : decl.text;
            if (value.size() > remaining) reject("meta variable byte limit exceeded");
            remaining -= value.size();
            values_.at(decl.name) = std::move(value);
        } catch (const std::exception &error) {
            throw std::runtime_error("Meta:" + decl.name + ": " + error.what());
        }
    }
}

Value State::value(View name, const Value &option) {
    if (!started_) reject("meta values are available only during execution");
    const auto bounded = [this](std::string text) {
        if (text.size() > limit_) reject("meta value byte limit exceeded");
        return Value(std::move(text));
    };
    if (const auto found = values_.find(name); found != values_.end()) return Value(found->second);
    if (name == "OS" || name == "Arch") {
        struct utsname host {};
        if (uname(&host) < 0) sysfail("meta uname");
        return Value(name == "OS" ? host.sysname : host.machine);
    }
    if (name == "UID") return Value(static_cast<int64_t>(getuid()));
    if (name == "GID") return Value(static_cast<int64_t>(getgid()));
    if (name == "UUID") {
        if (uuid_.empty()) uuid_ = uuid_v4();
        return Value(uuid_);
    }
    if (name == "ExitStat") return Value(static_cast<int64_t>(exit_status));
    if (name == "PWD") return bounded(std::filesystem::current_path().string());
    if (name == "Shell") return Value(shell_path);
    if (name == "Home") return bounded(getenv_text("HOME"));
    if (name == "FD") return Value(static_cast<int64_t>(run_.mode == TILLY_MODE_DAEMON ? STDERR_FILENO : STDOUT_FILENO));
    if (name == "CPUID") return Value(cpu_signature());
    if (name == "FileName") return bounded(std::filesystem::path(source_).filename().string());
    if (name == "DirName") {
        const auto parent = std::filesystem::path(source_).parent_path().string();
        return bounded(parent.empty() ? "." : parent);
    }
    if (name == "Time") return Value(static_cast<int64_t>(std::time(nullptr)));
    if (name == "ARGC") return Value(static_cast<int64_t>(run_.input_count));
    if (name == "ARGV") {
        if (option.is_integer()) {
            const auto idx = std::get<int64_t>(option.storage());
            if (idx < 1 || static_cast<uint64_t>(idx) > run_.input_count) reject("Meta:ARGV index out of range");
            const char *arg = run_.inputs[idx - 1];
            return bounded(arg ? arg : "");
        }
        Json args = Json::array();
        for (size_t i = 0; i < run_.input_count; ++i) args.push_back(run_.inputs[i] ? run_.inputs[i] : "");
        return bounded(dump(args));
    }
    if (name == "Env") {
        if (const auto *key = option.as_string()) {
            if (key->empty() || key->find_first_of("=") != std::string::npos ||
                key->find('\0') != std::string::npos) reject("invalid Meta:Env name");
            return bounded(getenv_text(key->c_str()));
        }
        Json env = Json::object();
        for (char **entry = environ; entry && *entry; ++entry) {
            const View item = *entry;
            if (const auto eq = item.find('='); eq != View::npos)
                env[std::string(item.substr(0, eq))] = item.substr(eq + 1);
        }
        return bounded(dump(env));
    }
    reject("unknown meta variable");
}
}
