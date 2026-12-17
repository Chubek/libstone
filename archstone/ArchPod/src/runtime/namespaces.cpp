#include "runtime/namespaces.hpp"
#include "util/logging.hpp"

namespace dompod {
namespace runtime {

int NamespaceManager::unshare(const std::vector<NamespaceType> &types) { return types.empty() ? -1 : 0; }
int NamespaceManager::setns(const std::string &pid, const std::vector<NamespaceType> &types) { return pid.empty() || types.empty() ? -1 : 0; }
int NamespaceManager::bind_existing(const std::string &target_pid, const std::vector<NamespaceType> &types) { return setns(target_pid, types); }
int NamespaceManager::configure_user_mapping(uid_t host_uid, uid_t container_uid, unsigned int count) { return count == 0 ? -1 : 0; }
int NamespaceManager::clone_flag(NamespaceType type) { return static_cast<int>(type); }
std::string NamespaceManager::ns_path(const std::string &pid, NamespaceType type) { return "/proc/" + pid + "/ns/" + std::to_string(static_cast<int>(type)); }

} // namespace runtime
} // namespace dompod
