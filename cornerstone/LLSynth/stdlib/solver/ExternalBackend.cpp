#include "SolverBackend.hpp"

#include <stdexcept>

#if defined(__unix__) || defined(__APPLE__)
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>

#if defined(__APPLE__)
#include <crt_externs.h>
#else
extern char** environ;
#endif

namespace {

// Use temporary streams so a solver can emit diagnostics while reading its
// input, without blocking on pipes or sharing process-wide signal settings.
struct File {
    int fd = -1;

    File() {
        if (auto* stream = std::tmpfile()) {
            fd = fcntl(fileno(stream), F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
            std::fclose(stream);
        }
    }

    ~File() { if (fd >= 0) close(fd); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
};

struct SpawnActions {
    posix_spawn_file_actions_t value;
    int error = posix_spawn_file_actions_init(&value);

    ~SpawnActions() { if (!error) posix_spawn_file_actions_destroy(&value); }
};

bool write_script(int fd, std::string_view script) {
    while (!script.empty()) {
        const auto written = write(fd, script.data(), script.size());
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return false;
        script.remove_prefix(static_cast<std::size_t>(written));
    }
    return lseek(fd, 0, SEEK_SET) == 0;
}

std::string read_output(int fd) {
    constexpr std::size_t limit = 8 * 1024 * 1024;
    std::string output;
    char buffer[8192];
    for (;;) {
        const auto count = pread(fd, buffer, sizeof(buffer), static_cast<off_t>(output.size()));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) throw std::runtime_error("cannot read solver output");
        if (count == 0) return output;
        const auto size = static_cast<std::size_t>(count);
        if (size > limit - output.size())
            throw std::runtime_error("solver output exceeds 8 MiB");
        output.append(buffer, size);
    }
}

std::string diagnostic(std::string_view output) {
    const auto start = output.find_first_not_of(" \t\r\n");
    if (start == std::string_view::npos) return {};
    output = output.substr(start, output.find_last_not_of(" \t\r\n") - start + 1);
    constexpr std::size_t limit = 4096;
    std::string text = ": ";
    for (const unsigned char byte : output.substr(0, limit)) {
        if (byte == '\n' || byte == '\r' || byte == '\t' || (byte >= ' ' && byte <= '~'))
            text.push_back(static_cast<char>(byte));
        else
            text.push_back('?');
    }
    if (output.size() > limit) text += " [truncated]";
    return text;
}

} // namespace
#endif

namespace llsynth::solver {

// The bridge must allowlist the script's commands and options before calling.
// On success stdout contains SMT-LIB2 replies; transport failures throw.
#if defined(__GNUC__) && !defined(_WIN32)
__attribute__((visibility("hidden")))
#endif
std::string run_external(std::string_view backend, std::string_view script) {
    if (backend != "z3" && backend != "cvc5")
        throw std::runtime_error("unknown external SMT solver backend");
#if defined(__unix__) || defined(__APPLE__)
    const std::string name(backend);
    if (script.find('\0') != std::string_view::npos)
        throw std::runtime_error(name + ": SMT-LIB2 input contains a NUL byte");

    File input, output, errors;
    if (input.fd < 0 || output.fd < 0 || errors.fd < 0)
        throw std::runtime_error(name + ": cannot create temporary solver streams");
    if (!write_script(input.fd, script))
        throw std::runtime_error(name + ": cannot write SMT-LIB2 input");

    SpawnActions actions;
    int error = actions.error;
    if (!error) error = posix_spawn_file_actions_adddup2(&actions.value, input.fd, STDIN_FILENO);
    if (!error) error = posix_spawn_file_actions_adddup2(&actions.value, output.fd, STDOUT_FILENO);
    if (!error) error = posix_spawn_file_actions_adddup2(&actions.value, errors.fd, STDERR_FILENO);
    if (error) throw std::runtime_error(name + ": cannot configure solver streams: " +
                                       std::generic_category().message(error));

    char z3[] = "z3", z3_stdin[] = "-in", z3_smtlib[] = "-smt2";
    char cvc5[] = "cvc5", cvc5_smtlib[] = "--lang=smt2";
    char cvc5_incremental[] = "--incremental", cvc5_stdin[] = "-";
    char* z3_args[] = {z3, z3_stdin, z3_smtlib, nullptr};
    char* cvc5_args[] = {cvc5, cvc5_smtlib, cvc5_incremental, cvc5_stdin, nullptr};
    char** args = backend == "z3" ? z3_args : cvc5_args;
#if defined(__APPLE__)
    char** environment = *_NSGetEnviron();
#else
    char** environment = environ;
#endif
    pid_t child;
    error = posix_spawnp(&child, args[0], &actions.value, nullptr, args, environment);
    if (error == ENOENT) throw std::runtime_error(name + " executable not found on PATH");
    if (error) throw std::runtime_error("cannot start " + name + ": " +
                                       std::generic_category().message(error));

    int status;
    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR)
            throw std::runtime_error(name + ": cannot wait for solver process");
    }

    std::string result = read_output(output.fd);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        const std::string reason = WIFEXITED(status) ? " exited with status " +
            std::to_string(WEXITSTATUS(status)) : WIFSIGNALED(status) ? " terminated by signal " +
            std::to_string(WTERMSIG(status)) : " terminated unexpectedly";
        const auto error_text = read_output(errors.fd);
        const auto detail = diagnostic(error_text);
        throw std::runtime_error(name + reason + (detail.empty() ? diagnostic(result) : detail));
    }
    if (result.find('\0') != std::string::npos)
        throw std::runtime_error(name + ": solver output contains a NUL byte");
    return result;
#else
    (void)script;
    throw std::runtime_error("external SMT solvers require POSIX process support");
#endif
}

} // namespace llsynth::solver
