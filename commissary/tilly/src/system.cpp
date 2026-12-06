#include "ccamr/ccamr.hpp"
#include "system.hpp"
#include "meta.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cctype>
#include <cstdlib>
#include <dlfcn.h>
#include <fcntl.h>
#include <memory>
#include <spawn.h>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>

extern char** environ;

namespace {
using ccamr::Value;
using Args = std::span<const Value>;

const std::string& string_arg(Args args, size_t i) {
    if (i >= args.size() || !args[i].as_string())
        throw std::runtime_error("expected string argument");
    return *args[i].as_string();
}

const char* c_string(const std::string& text) {
    if (text.find('\0') != std::string::npos)
        throw std::runtime_error("embedded NUL in host argument");
    return text.c_str();
}

int int_arg(Args args, size_t i) {
    if (i >= args.size() || !args[i].is_integer())
        throw std::runtime_error("expected integer argument");
    auto number = std::get<int64_t>(args[i].storage());
    if (number < 0 || number > INT_MAX)
        throw std::runtime_error("integer argument out of range");
    return static_cast<int>(number);
}

[[noreturn]] void fail(const char* operation, int code = errno) {
    throw std::system_error(code, std::generic_category(), operation);
}

int exit_status(int status) {
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    throw std::runtime_error("unexpected child status");
}

Value run_argv(ccamr::State&, Args args, ccamr::Span) {
    if (args.empty()) throw std::runtime_error("Exec requires a program");
    std::vector<char*> argv;
    for (size_t i = 0; i < args.size(); ++i)
        argv.push_back(const_cast<char*>(c_string(string_arg(args, i))));
    argv.push_back(nullptr);
    pid_t pid;
    int error = posix_spawnp(&pid, argv.front(), nullptr, nullptr, argv.data(), environ);
    if (error) fail("posix_spawnp", error);
    int status;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) fail("waitpid");
    }
    const int code = exit_status(status);
    tilly_meta::record_exit_status(code);
    return Value(code);
}

Value shell(ccamr::State&, Args args, ccamr::Span) {
    int status = std::system(c_string(string_arg(args, 0)));
    if (status < 0) fail("system");
    const int code = exit_status(status);
    tilly_meta::record_exit_status(code);
    return Value(code);
}

struct CloseLibrary {
    void operator()(void* handle) const noexcept { dlclose(handle); }
};
using Library = std::unique_ptr<void, CloseLibrary>;
std::vector<Library> libraries;
std::vector<int> descriptors;

Value load_library(ccamr::State&, Args args, ccamr::Span) {
    Library library(dlopen(c_string(string_arg(args, 0)), RTLD_NOW | RTLD_LOCAL));
    if (!library) throw std::runtime_error(std::string("dlopen: ") + dlerror());
    libraries.push_back(std::move(library));
    return Value(static_cast<int64_t>(libraries.size() - 1));
}

Value has_symbol(ccamr::State&, Args args, ccamr::Span) {
    auto handle = libraries.at(int_arg(args, 0)).get();
    dlerror();
    dlsym(handle, c_string(string_arg(args, 1)));
    return Value(dlerror() == nullptr);
}

Value syscall_dispatch(ccamr::State&, Args args, ccamr::Span) {
    const auto& name = string_arg(args, 0);
    if (name == "getpid") return Value(static_cast<int64_t>(getpid()));
    if (name == "getppid") return Value(static_cast<int64_t>(getppid()));
    if (name == "getuid") return Value(static_cast<int64_t>(getuid()));
    if (name == "open") {
        int fd = open(c_string(string_arg(args, 1)), O_RDONLY | O_CLOEXEC);
        if (fd < 0) fail("open");
        try { descriptors.push_back(fd); }
        catch (...) { close(fd); throw; }
        return Value(fd);
    }
    if (name == "close") {
        int fd = int_arg(args, 1);
        auto owned = std::find(descriptors.begin(), descriptors.end(), fd);
        if (owned == descriptors.end()) throw std::runtime_error("descriptor is not owned by Tilly");
        descriptors.erase(owned);
        if (close(fd) < 0) fail("close");
        return Value(0);
    }
    if (name == "read") {
        int fd = int_arg(args, 1);
        int size = int_arg(args, 2);
        if (size > 1024 * 1024) throw std::runtime_error("read limit is 1 MiB");
        std::string buffer(size, '\0');
        ssize_t used;
        do { used = read(fd, buffer.data(), buffer.size()); } while (used < 0 && errno == EINTR);
        if (used < 0) fail("read");
        buffer.resize(used);
        return Value(std::move(buffer));
    }
    if (name == "write") {
        const auto& data = string_arg(args, 2);
        const int fd = int_arg(args, 1);
        ssize_t used;
        do { used = write(fd, data.data(), data.size()); } while (used < 0 && errno == EINTR);
        if (used < 0) fail("write");
        return Value(static_cast<int64_t>(used));
    }
    throw std::runtime_error("unknown system call " + name);
}

Value environment(ccamr::State&, Args args, ccamr::Span) {
    const char* value = std::getenv(c_string(string_arg(args, 0)));
    return value ? Value(value) : Value();
}

void skip_space(const char*& input) {
    while (std::isspace(static_cast<unsigned char>(*input))) ++input;
}

bool atom_delimiter(char ch) {
    return ch == '(' || ch == ')' || std::isspace(static_cast<unsigned char>(ch));
}

void render_sexpr(const char*& input, std::string& out, unsigned depth) {
    skip_space(input);
    if (depth > 128 || !*input || *input == ')')
        throw std::runtime_error("invalid S-expression");
    if (*input == '(') {
        ++input;
        out += '(';
        skip_space(input);
        while (*input != ')') {
            render_sexpr(input, out, depth + 1);
            skip_space(input);
            if (*input != ')') out += ' ';
        }
        ++input;
        out += ')';
        return;
    }
    std::string atom;
    if (*input == '"') {
        ++input;
        while (*input && *input != '"') {
            char ch = *input++;
            if (ch == '\\' && *input) {
                ch = *input++;
                if (ch == 'n') ch = '\n';
                else if (ch == 't') ch = '\t';
            }
            atom += ch;
        }
        if (!*input) throw std::runtime_error("invalid S-expression");
        ++input;
    } else {
        while (*input && !atom_delimiter(*input)) atom += *input++;
    }
    const bool quote = atom.empty() || std::any_of(atom.begin(), atom.end(), [](char ch) {
        return atom_delimiter(ch) || ch == '"' || ch == '\\';
    });
    if (quote) out += '"';
    for (char ch : atom) {
        if (ch == '\n') out += "\\n";
        else {
            if (ch == '"' || ch == '\\') out += '\\';
            out += ch;
        }
    }
    if (quote) out += '"';
}

Value sexpr(ccamr::State&, Args args, ccamr::Span) {
    const char* input = c_string(string_arg(args, 0));
    std::string result;
    render_sexpr(input, result, 0);
    skip_space(input);
    if (*input) throw std::runtime_error("trailing input after S-expression");
    return Value(std::move(result));
}
}

void register_system(ccamr::State& state) {
    state.register_function("tilly_exec", run_argv);
    state.register_function("tilly_shell", shell);
    state.register_function("tilly_dlopen", load_library);
    state.register_function("tilly_dlsym", has_symbol);
    state.register_function("tilly_syscall", syscall_dispatch);
    state.register_function("tilly_getenv", environment);
    state.register_function("tilly_sexpr", sexpr);
}
