#ifndef DOMPOD_RUNTIME_NAMESPACES_HPP
#define DOMPOD_RUNTIME_NAMESPACES_HPP

#include <string>
#include <vector>

namespace dompod {
namespace runtime {

enum class NamespaceType {
    Mount,
    PID,
    Network,
    IPC,
    UTS,
    User,
    Cgroup
};

struct NamespaceMapping {
    NamespaceType type;
    std::string path;
};

class NamespaceManager {
public:
    int unshare(const std::vector<NamespaceType> &types);
    int setns(const std::string &pid, const std::vector<NamespaceType> &types);
    int bind_existing(const std::string &target_pid,
                      const std::vector<NamespaceType> &types);
    int configure_user_mapping(uid_t host_uid, uid_t container_uid,
                               unsigned int count);

private:
    int clone_flag(NamespaceType type);
    std::string ns_path(const std::string &pid, NamespaceType type);
};

} // namespace runtime
} // namespace dompod

#endif
