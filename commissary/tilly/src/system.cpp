#include "ccamr/ccamr.hpp"
#include "system.hpp"
#include "meta.hpp"
#include "mulib-sexpr.h"
#include "mulib-syscall.h"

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
        catch (...) { mulib_syscall_close(fd); throw; }
        return Value(fd);
    }
    if (name == "close") {
        int fd = int_arg(args, 1);
        auto owned = std::find(descriptors.begin(), descriptors.end(), fd);
        if (owned == descriptors.end()) throw std::runtime_error("descriptor is not owned by Tilly");
        descriptors.erase(owned);
        if (mulib_syscall_close(fd) < 0) fail("close");
        return Value(0);
    }
    if (name == "read") {
        int fd = int_arg(args, 1);
        int size = int_arg(args, 2);
        if (size > 1024 * 1024) throw std::runtime_error("read limit is 1 MiB");
        std::string buffer(size, '\0');
        size_t used;
        if (mulib_syscall_read(fd, buffer.data(), buffer.size(), &used) < 0) fail("read");
        buffer.resize(used);
        return Value(std::move(buffer));
    }
    if (name == "write") {
        const auto& data = string_arg(args, 2);
        size_t used;
        if (mulib_syscall_write(int_arg(args, 1), data.data(), data.size(), &used) < 0) fail("write");
        return Value(static_cast<int64_t>(used));
    }
    throw std::runtime_error("unknown system call " + name);
}

Value environment(ccamr::State&, Args args, ccamr::Span) {
    const char* value = std::getenv(c_string(string_arg(args, 0)));
    return value ? Value(value) : Value();
}

Value sexpr(ccamr::State&, Args args, ccamr::Span) {
    const auto& input = string_arg(args, 0);
    const char* end = nullptr;
    std::unique_ptr<mulib_sexpr_t, decltype(&mulib_sexpr_destroy)> tree(
        mulib_sexpr_parse(c_string(input), &end), mulib_sexpr_destroy);
    if (!tree) throw std::runtime_error("invalid S-expression");
    while (std::isspace(static_cast<unsigned char>(*end))) ++end;
    if (*end) throw std::runtime_error("trailing input after S-expression");
    std::unique_ptr<char, decltype(&std::free)> text(mulib_sexpr_render(tree.get()), std::free);
    if (!text) throw std::runtime_error("cannot render S-expression");
    return Value(text.get());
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
