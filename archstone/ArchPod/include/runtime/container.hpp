#ifndef DOMPOD_RUNTIME_CONTAINER_HPP
#define DOMPOD_RUNTIME_CONTAINER_HPP

#include <string>
#include <vector>
#include <nlohmann/json_fwd.hpp>

namespace dompod {
namespace runtime {

enum class ContainerState {
    Creating,
    Created,
    Running,
    Paused,
    Stopped,
    Deleted
};

struct ContainerSpec {
    std::string id;
    std::string bundle_path;
    std::string rootfs_path;
    std::vector<std::string> command;
    std::vector<std::string> env;
    std::string cwd;
    bool terminal = false;
    bool detached = false;
};

class Container {
public:
    explicit Container(const ContainerSpec &spec);
    int create();
    int start();
    int stop(int signal = 15);
    int kill(int signal = 9);
    int delete_container(bool force = false);
    ContainerState state() const;
    int pid() const;
    nlohmann::json to_json() const;
    const ContainerSpec &spec() const;

private:
    ContainerSpec spec_;
    ContainerState state_;
    int init_pid_;
    int write_state();
    void read_state();
    int exec_hook(const std::string &stage);
};

} // namespace runtime
} // namespace dompod

#endif
