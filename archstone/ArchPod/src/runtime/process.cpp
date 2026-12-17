#include "runtime/process.hpp"
#include "util/logging.hpp"
#include <unistd.h>
#include <sys/wait.h>
#include <signal.h>
#include <cerrno>
#include <cstdlib>

namespace dompod {
namespace runtime {

ProcessRunner::ProcessRunner(const ProcessSpec &spec) : spec_(spec), child_pid_(-1), waited_(false) {}
int ProcessRunner::run() {
    if (spec_.args.empty() || spec_.args.front().empty() || child_pid_ > 0) return -1;
    child_pid_ = fork(); if (child_pid_ < 0) return -1;
    if (child_pid_ == 0) {
        if (!spec_.cwd.empty() && chdir(spec_.cwd.c_str()) != 0) _exit(126);
        if (spec_.gid > 0 && setgid(static_cast<gid_t>(spec_.gid)) != 0) _exit(126);
        if (spec_.uid > 0 && setuid(static_cast<uid_t>(spec_.uid)) != 0) _exit(126);
        for (const auto &entry : spec_.env) {
            auto eq = entry.find('=');
            if (eq != std::string::npos) {
                std::string key = entry.substr(0, eq);
                setenv(key.c_str(), entry.substr(eq + 1).c_str(), 1);
            }
        }
        std::vector<char*> argv; for (auto &a : spec_.args) argv.push_back(const_cast<char*>(a.c_str())); argv.push_back(nullptr);
        execvp(argv[0], argv.data()); _exit(127);
    } return 0;
}
int ProcessRunner::wait() {
    if (child_pid_ <= 0 || waited_) return -1;
    int st;
    pid_t result;
    do {
        result = ::waitpid(child_pid_, &st, 0);
    } while (result < 0 && errno == EINTR);
    if (result < 0) return -1;
    waited_ = true;
    return WIFEXITED(st) ? WEXITSTATUS(st) : (WIFSIGNALED(st) ? 128 + WTERMSIG(st) : -1);
}
int ProcessRunner::signal(int sig) {
    if (child_pid_ <= 0 || waited_ || sig <= 0) return -1;
    return ::kill(child_pid_, sig);
}
int ProcessRunner::setup_stdio() { return 0; }
int ProcessRunner::setup_console() { return 0; }

} // namespace runtime
} // namespace dompod
