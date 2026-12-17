#include "runtime/container.hpp"
#include "runtime/hooks.hpp"
#include "util/logging.hpp"
#include "util/file.hpp"
#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>
#include <cerrno>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cstdlib>
#include <algorithm>

namespace dompod {
namespace runtime {

Container::Container(const ContainerSpec &spec)
    : spec_(spec), state_(ContainerState::Creating), init_pid_(0) {
    if (!spec_.id.empty()) read_state();
}

static std::string state_root() {
    const char *root = std::getenv("DOMPOD_RUN_ROOT");
    return root && *root ? root : "/run/dompod";
}

static bool valid_id(const std::string &id) {
    return !id.empty() && id != "." && id != ".." &&
           id.find_first_of("/\\") == std::string::npos &&
           std::all_of(id.begin(), id.end(), [](unsigned char c){ return c >= 0x20 && c != 0x7f; });
}

int Container::create() {
    if (!valid_id(spec_.id)) return -1;
    if (state_ != ContainerState::Creating) return -1;
    auto logger = util::get_logger("runtime");
    logger->info("Creating container: {}", spec_.id);
    state_ = ContainerState::Created;
    if (write_state() != 0) {
        state_ = ContainerState::Creating;
        return -1;
    }
    return 0;
}

int Container::start() {
    if (!valid_id(spec_.id) || state_ != ContainerState::Created ||
        spec_.command.empty() || spec_.command.front().empty()) return -1;
    auto logger = util::get_logger("runtime");
    logger->info("Starting container: {}", spec_.id);
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        if (!spec_.cwd.empty() && chdir(spec_.cwd.c_str()) != 0) _exit(126);
        for (const auto &entry : spec_.env) {
            auto eq = entry.find('=');
            if (eq != std::string::npos) {
                std::string key = entry.substr(0, eq);
                setenv(key.c_str(), entry.substr(eq + 1).c_str(), 1);
            }
        }
        std::vector<char *> argv;
        for (const auto &arg : spec_.command) argv.push_back(const_cast<char *>(arg.c_str()));
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    init_pid_ = static_cast<int>(pid);
    state_ = ContainerState::Running;
    if (write_state() != 0) {
        ::kill(init_pid_, SIGKILL);
        while (::waitpid(init_pid_, nullptr, 0) < 0 && errno == EINTR) {}
        init_pid_ = 0;
        state_ = ContainerState::Created;
        return -1;
    }
    return 0;
}

int Container::stop(int signal) {
    if (!valid_id(spec_.id) || state_ != ContainerState::Running) return -1;
    auto logger = util::get_logger("runtime");
    logger->info("Stopping container: {}", spec_.id);
    if (signal > 0 && init_pid_ > 0) ::kill(init_pid_, signal);
    if (signal > 0 && init_pid_ > 0) {
        int status = 0;
        while (::waitpid(init_pid_, &status, 0) < 0 && errno == EINTR) {}
    }
    init_pid_ = 0;
    state_ = ContainerState::Stopped;
    return write_state();
}

int Container::kill(int signal) {
    auto logger = util::get_logger("runtime");
    logger->info("Killing container: {}", spec_.id);
    if (!valid_id(spec_.id) || signal <= 0 || state_ != ContainerState::Running) return -1;
    if (init_pid_ > 0 && ::kill(init_pid_, signal) != 0) return -1;
    state_ = ContainerState::Stopped;
    return write_state();
}

int Container::delete_container(bool force) {
    if (!valid_id(spec_.id)) return -1;
    auto logger = util::get_logger("runtime");
    logger->info("Deleting container: {}", spec_.id);
    if (!force && state_ == ContainerState::Running) return -1;
    if (force && init_pid_ > 0) {
        ::kill(init_pid_, SIGKILL);
        int status = 0;
        while (::waitpid(init_pid_, &status, 0) < 0 && errno == EINTR) {}
    }
    std::error_code ec; std::filesystem::remove_all(state_root() + "/" + spec_.id, ec);
    if (ec) return -1;
    init_pid_ = 0;
    state_ = ContainerState::Deleted;
    return 0;
}

ContainerState Container::state() const {
    return state_;
}

int Container::pid() const {
    return init_pid_;
}

nlohmann::json Container::to_json() const {
    nlohmann::json j;
    j["id"] = spec_.id;
    j["bundle"] = spec_.bundle_path;
    j["rootfs"] = spec_.rootfs_path;
    j["command"] = spec_.command;
    j["env"] = spec_.env;
    j["cwd"] = spec_.cwd;
    j["terminal"] = spec_.terminal;
    j["detached"] = spec_.detached;
    j["pid"] = init_pid_;
    j["status"] = static_cast<int>(state_);
    return j;
}

int Container::write_state() {
    if (!valid_id(spec_.id)) return -1;
    nlohmann::json j = to_json();
    auto dir = state_root() + "/" + spec_.id;
    return util::write_file(dir + "/state.json", j.dump(2));
}

void Container::read_state() {
    if (!valid_id(spec_.id)) return;
    auto content = util::read_file(state_root() + "/" + spec_.id + "/state.json");
    if (content.empty()) return;
    try {
        auto j = nlohmann::json::parse(content);
        spec_.bundle_path = j.value("bundle", spec_.bundle_path);
        spec_.rootfs_path = j.value("rootfs", spec_.rootfs_path);
        spec_.command = j.value("command", spec_.command);
        spec_.env = j.value("env", spec_.env);
        spec_.cwd = j.value("cwd", spec_.cwd);
        spec_.terminal = j.value("terminal", spec_.terminal);
        spec_.detached = j.value("detached", spec_.detached);
        init_pid_ = j.value("pid", 0);
        int status = j.value("status", static_cast<int>(ContainerState::Creating));
        if (status >= static_cast<int>(ContainerState::Creating) &&
            status <= static_cast<int>(ContainerState::Deleted))
            state_ = static_cast<ContainerState>(status);
    } catch (...) {}
}

int Container::exec_hook(const std::string &stage) {
    return 0;
}

const ContainerSpec &Container::spec() const {
    return spec_;
}

} // namespace runtime
} // namespace dompod
