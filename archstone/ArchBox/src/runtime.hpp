#pragma once

#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include <sys/types.h>

namespace archbox {

namespace fs = std::filesystem;

struct Settings {
    std::string backend = "namespace";
    std::string network = "none";
    std::vector<std::string> whitelist;
    std::vector<std::string> blacklist;
    std::string proxy;
    fs::path virtual_env;
    std::vector<std::string> environment;
    std::vector<std::string> plugins;
    std::vector<std::string> extensions;
    std::vector<std::string> bpf_plugins;
    fs::path cgroup_parent;
    std::string dbus_address;
    bool dbus = false;
    fs::path script;
};

struct Paths {
    fs::path project;
    fs::path home;
    fs::path local;
    fs::path root_config;
};

Paths resolve_paths(const fs::path &project);
Settings load_settings(const Paths &paths);
void init_local(const fs::path &project);
fs::path find_addon(const Paths &paths, const char *directory, const std::string &name);

void apply_scripts(Settings &settings, const Paths &paths);
void apply_native_plugins(Settings &settings, const Paths &paths);

class BpfSandbox {
public:
    BpfSandbox(const Settings &settings, const Paths &paths);
    ~BpfSandbox();
    BpfSandbox(const BpfSandbox &) = delete;
    BpfSandbox &operator=(const BpfSandbox &) = delete;
    void attach(pid_t pid);
private:
    struct State;
    State *state_ = nullptr;
};

class Bus {
public:
    explicit Bus(const Settings &settings);
    ~Bus();
    Bus(const Bus &) = delete;
    Bus &operator=(const Bus &) = delete;
    void started(pid_t pid);
    void finished(int exit_code, int signal);
    void dispatch();
    int fd() const noexcept;
private:
    struct State;
    State *state_ = nullptr;
};

struct ExitStatus {
    int exit_code;
    int signal;
};

ExitStatus launch(const Settings &settings, const Paths &paths, const char *const *argv);
bool is_exec_error(const std::error_code &error) noexcept;

} // namespace archbox
