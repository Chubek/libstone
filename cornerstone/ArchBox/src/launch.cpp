#include "runtime.hpp"

#include "mulib-namespace-exec.h"

#include <algorithm>
#include <cerrno>
#include <map>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <linux/magic.h>
#include <linux/openat2.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <unistd.h>

namespace archbox {
namespace {

[[noreturn]] void launch_error(const std::string &operation, int error)
{
    throw std::system_error(error, std::generic_category(), "ArchBox: " + operation);
}

class ExecErrorCategory final : public std::error_category {
public:
    const char *name() const noexcept override { return "archbox.exec"; }
    std::string message(int error) const override { return std::generic_category().message(error); }
    std::error_condition default_error_condition(int error) const noexcept override
    {
        return std::generic_category().default_error_condition(error);
    }
};

const ExecErrorCategory exec_error_category;

bool contains(const fs::path &directory, const fs::path &path)
{
    return std::mismatch(directory.begin(), directory.end(), path.begin(), path.end()).first
           == directory.end();
}

class Source {
public:
    explicit Source(const fs::path &path, bool directory)
    {
        open_how how{};
        how.flags = O_PATH | O_CLOEXEC | (directory ? O_DIRECTORY : 0);
        how.resolve = RESOLVE_NO_SYMLINKS;
        fd_ = static_cast<int>(syscall(SYS_openat2, AT_FDCWD, path.c_str(), &how, sizeof(how)));
        if (fd_ < 0)
            launch_error("open mount source " + path.string(), errno);
        if (fd_ < 3) {
            const int replacement = fcntl(fd_, F_DUPFD_CLOEXEC, 3);
            const int error = errno;
            close(fd_);
            fd_ = replacement;
            if (fd_ < 0)
                launch_error("keep mount source above standard descriptors", error);
        }
    }

    ~Source() { if (fd_ >= 0) close(fd_); }
    Source(Source &&other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    Source(const Source &) = delete;
    Source &operator=(const Source &) = delete;
    int fd() const { return fd_; }

private:
    int fd_;
};

struct Mount {
    Source source;
    fs::path source_path;
    bool writable;
    bool device;
};

// Expose the toolchain and system configuration read-only, the workspace
// read-write, and cwd/virtualenv read-only when outside the workspace. A
// caller-selected path grants access to the files at that path. Unselected
// home, runtime and device trees are absent. Mounts do not import submounts.
class Filesystem {
public:
    Filesystem(const fs::path &project, const fs::path &cwd, const fs::path &venv)
    {
        for (const auto *name : {"/dev", "/proc", "/sys", "/run", "/tmp", "/var", "/var/tmp", "/dev/shm"})
            directories_.emplace(name, 0755);
        for (const auto *name : {"/tmp", "/var/tmp", "/dev/shm"})
            directories_.at(name) = 01777;

        add_directory("/usr", fs::canonical("/usr"), false);
        add_directory("/etc", fs::canonical("/etc"), false);
        for (const auto *name : {"/bin", "/sbin", "/lib", "/lib32", "/lib64", "/opt"}) {
            if (fs::exists(name))
                add_directory(name, fs::canonical(name), false);
        }
        add_device("null", 1, 3);
        add_device("zero", 1, 5);
        add_device("full", 1, 7);
        add_device("random", 1, 8);
        add_device("urandom", 1, 9);
        add_device("tty", 5, 0);

        const auto in_system_tree = [this](const fs::path &path) {
            return std::any_of(mounts_.begin(), mounts_.end(), [&](const auto &entry) {
                return !entry.second.device && contains(entry.first, path);
            });
        };
        const bool writable_project = project != "/" && !in_system_tree(project);
        const bool system_cwd = in_system_tree(cwd);
        const bool system_venv = !venv.empty() && in_system_tree(venv);
        if (project != "/")
            add_directory(project, project, writable_project);
        if (cwd != "/" && cwd != project)
            add_directory(cwd, cwd, !system_cwd && writable_project && contains(project, cwd));
        if (!venv.empty() && venv != project && venv != cwd)
            add_directory(venv, venv, !system_venv && writable_project && contains(project, venv));

        for (const auto &[path, mode] : directories_)
            directories.push_back({path.c_str(), mode});
        for (const auto &[path, mount] : mounts_)
            mounts.push_back({mount.source.fd(), mount.source_path.c_str(), path.c_str(),
                              mount.writable, mount.device});
    }

    std::vector<mulib_ns_exec_directory_t> directories;
    std::vector<mulib_ns_exec_mount_t> mounts;

private:
    void add_directory(const fs::path &target, const fs::path &source, bool writable)
    {
        if (mounts_.contains(target))
            return;
        if (target == "/" || contains("/dev", target) || contains("/proc", target) ||
            contains("/sys", target))
            throw std::invalid_argument("ArchBox: cannot expose host system path " + target.string());
        Source fd(source, true);
        struct statfs info{};
        if (fstatfs(fd.fd(), &info) < 0)
            launch_error("inspect mount source " + source.string(), errno);
        if (info.f_type == CGROUP_SUPER_MAGIC || info.f_type == CGROUP2_SUPER_MAGIC ||
            info.f_type == PROC_SUPER_MAGIC || info.f_type == SYSFS_MAGIC)
            throw std::invalid_argument("ArchBox: cannot expose host kernel filesystem " + source.string());
        mounts_.emplace(target, Mount{std::move(fd), source, writable, false});
        for (auto part = target; part != "/"; part = part.parent_path())
            directories_.try_emplace(part, 0755);
    }

    void add_device(const char *name, unsigned major_number, unsigned minor_number)
    {
        const fs::path path = fs::path("/dev") / name;
        Source fd(path, false);
        struct stat status{};
        if (fstat(fd.fd(), &status) < 0)
            launch_error("inspect sandbox device " + path.string(), errno);
        if (!S_ISCHR(status.st_mode) || status.st_rdev != makedev(major_number, minor_number))
            throw std::runtime_error("ArchBox: unexpected sandbox device at " + path.string());
        mounts_.emplace(path, Mount{std::move(fd), path, true, true});
    }

    std::map<fs::path, mode_t> directories_;
    std::map<fs::path, Mount> mounts_;
};

class Command {
public:
    Command(const Settings &settings, const fs::path &venv, const char *name)
    {
        std::map<std::string, std::string> values;
        for (const auto *const *entry = environ; entry && *entry; ++entry) {
            const std::string_view value(*entry);
            const auto equals = value.find('=');
            if (equals != 0 && equals != value.npos)
                values.try_emplace(std::string(value.substr(0, equals)), value.substr(equals + 1));
        }
        if (!settings.proxy.empty()) {
            if (settings.proxy.find('\0') != std::string::npos)
                throw std::invalid_argument("ArchBox: proxy contains NUL");
            for (const auto *key : {"http_proxy", "https_proxy", "all_proxy",
                                    "HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY"})
                values[key] = settings.proxy;
        }
        for (const auto &entry : settings.environment) {
            const auto equals = entry.find('=');
            if (equals == 0 || equals == entry.npos || entry.find('\0') != entry.npos)
                throw std::invalid_argument("ArchBox: environment entries must use NAME=VALUE");
            values[entry.substr(0, equals)] = entry.substr(equals + 1);
        }

        constexpr auto default_path = "/usr/bin:/bin";
        if (!venv.empty()) {
            auto [path, inserted] = values.try_emplace("PATH", default_path);
            (void)inserted;
            path->second = (venv / "bin").string() + ":" + path->second;
            values["VIRTUAL_ENV"] = venv.string();
        }
        for (const auto &[key, value] : values)
            environment_.push_back(key + "=" + value);
        for (const auto &entry : environment_)
            environment.push_back(entry.c_str());
        environment.push_back(nullptr);

        if (std::string_view(name).find('/') != std::string_view::npos) {
            executables_.emplace_back(name);
        } else {
            const auto path = values.find("PATH");
            std::string_view remaining = path == values.end()
                ? std::string_view(default_path) : std::string_view(path->second);
            for (;;) {
                const auto colon = remaining.find(':');
                const auto directory = remaining.substr(0, colon);
                executables_.push_back(directory.empty() ? name : std::string(directory) + "/" + name);
                if (colon == remaining.npos)
                    break;
                remaining.remove_prefix(colon + 1);
            }
        }
        for (const auto &executable : executables_)
            executables.push_back(executable.c_str());
        executables.push_back(nullptr);
    }

    std::vector<const char *> environment;
    std::vector<const char *> executables;

private:
    std::vector<std::string> environment_;
    std::vector<std::string> executables_;
};

class Child {
public:
    Child() = default;
    ~Child() { mulib_ns_exec_cancel(&handle); }
    Child(const Child &) = delete;
    Child &operator=(const Child &) = delete;
    mulib_ns_exec_t handle = MULIB_NS_EXEC_INIT;
};

void wait_readable(int watched, Bus &bus)
{
    for (;;) {
        pollfd descriptors[] = {{watched, POLLIN, 0}, {bus.fd(), POLLIN, 0}};
        const int ready = poll(descriptors, 2, -1);
        if (ready < 0) {
            if (errno == EINTR)
                continue;
            launch_error("poll sandbox", errno);
        }
        if (descriptors[1].revents)
            bus.dispatch();
        if (descriptors[0].revents & POLLNVAL)
            launch_error("poll sandbox", EBADF);
        if (descriptors[0].revents)
            return;
    }
}

const char *setup_operation(int stage)
{
    switch (stage) {
    case MULIB_NS_EXEC_GATE: return "wait for sandbox release";
    case MULIB_NS_EXEC_ID_MAP: return "map sandbox identity";
    case MULIB_NS_EXEC_ROOT: return "build and pivot to sandbox root";
    case MULIB_NS_EXEC_MOUNT_SOURCE: return "reopen sandbox mount source";
    case MULIB_NS_EXEC_MOUNT_TARGET: return "open sandbox mount target";
    case MULIB_NS_EXEC_MOUNT_CLONE: return "clone sandbox mount source";
    case MULIB_NS_EXEC_MOUNT_ATTR: return "restrict sandbox mount";
    case MULIB_NS_EXEC_MOUNT_ATTACH: return "attach sandbox mount";
    case MULIB_NS_EXEC_PROC: return "mount private procfs";
    case MULIB_NS_EXEC_CWD: return "restore command working directory";
    case MULIB_NS_EXEC_FDS: return "isolate inherited descriptors";
    case MULIB_NS_EXEC_CREDS: return "drop capabilities and set no_new_privs";
    case MULIB_NS_EXEC_FORK: return "start the command inside the PID namespace";
    case MULIB_NS_EXEC_FILTER: return "install syscall restrictions";
    case MULIB_NS_EXEC_SIGNALS: return "reset command signal handling";
    default: return "initialize sandbox";
    }
}

} // namespace

bool is_exec_error(const std::error_code &error) noexcept
{
    return error.category() == exec_error_category;
}

ExitStatus launch(const Settings &settings, const Paths &paths, const char *const *argv)
{
    if (!argv || !argv[0] || !*argv[0])
        throw std::invalid_argument("ArchBox: expected a command");
    const bool ebpf = settings.backend == "ebpf";
    auto network = MULIB_NS_EXEC_NET_NONE;
    if (settings.network == "host")
        network = MULIB_NS_EXEC_NET_HOST;
    else if (settings.network == "filter")
        network = MULIB_NS_EXEC_NET_FILTERED;
    unsigned stdio_mask = 0;
    for (int fd = 0; fd < 3; ++fd) {
        if (fcntl(fd, F_GETFD) >= 0)
            stdio_mask |= 1u << fd;
        else if (errno != EBADF)
            launch_error("inspect standard descriptors", errno);
    }

    if (settings.virtual_env.native().find('\0') != std::string::npos ||
        paths.project.native().find('\0') != std::string::npos)
        throw std::invalid_argument("ArchBox: launch path contains NUL");
    const auto cwd = fs::current_path();
    const auto project = paths.project.empty() ? cwd : fs::canonical(paths.project);
    const auto venv = settings.virtual_env.empty() ? fs::path{} : fs::canonical(settings.virtual_env);
    const Filesystem filesystem(project, cwd, venv);
    const Command command(settings, venv, argv[0]);
    const mulib_ns_exec_spec_t spec = {
        cwd.c_str(), command.executables.data(), argv, command.environment.data(),
        filesystem.directories.data(), filesystem.directories.size(),
        filesystem.mounts.data(), filesystem.mounts.size(), stdio_mask, network
    };

    Bus bus(settings);
    std::unique_ptr<BpfSandbox> bpf;
    if (ebpf)
        bpf = std::make_unique<BpfSandbox>(settings, paths);
    Child child; // Reap the namespace before detaching its eBPF policy.
    if (mulib_ns_exec_start(&child.handle, &spec) < 0)
        launch_error("create sandbox namespaces", errno);
    if (bpf)
        bpf->attach(child.handle.pid);
    if (mulib_ns_exec_release(&child.handle) < 0)
        launch_error("release sandbox child", errno);

    wait_readable(child.handle.startup, bus);
    mulib_ns_exec_error_t error{};
    const int startup = mulib_ns_exec_startup(&child.handle, &error);
    if (startup < 0)
        launch_error("read sandbox setup status", errno);
    if (startup > 0) {
        if (error.stage == MULIB_NS_EXEC_PROGRAM)
            throw std::system_error(error.error, exec_error_category,
                                    std::string("ArchBox: execute command ") + argv[0]);
        std::string operation = setup_operation(error.stage);
        if (error.mount_index < filesystem.mounts.size())
            operation += std::string(" ") + filesystem.mounts[error.mount_index].target;
        launch_error(operation, error.error);
    }

    bus.started(child.handle.pid);
    wait_readable(child.handle.pidfd, bus);
    int status;
    if (mulib_ns_exec_wait(&child.handle, &status) < 0)
        launch_error("read command exit status", errno);
    const ExitStatus result{
        WIFEXITED(status) ? WEXITSTATUS(status) : 0,
        WIFSIGNALED(status) ? WTERMSIG(status) : 0
    };
    bus.finished(result.exit_code, result.signal);
    return result;
}

} // namespace archbox
