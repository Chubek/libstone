#include "runtime/selinux.hpp"
#include "util/logging.hpp"

namespace dompod {
namespace runtime {

int SelinuxManager::set_process_label(const std::string &label) { if (label.empty()) return -1; current_label_=label; return 0; }
int SelinuxManager::set_file_label(const std::string &path, const std::string &label) { return path.empty() || label.empty() ? -1 : 0; }
int SelinuxManager::relabel_volume(const std::string &path, bool shared) { (void)shared; return path.empty() ? -1 : 0; }
std::string SelinuxManager::generate_container_label(const std::string &container_id) { return container_id.empty() ? std::string{} : "system_u:system_r:container_t:s0:" + container_id; }

} // namespace runtime
} // namespace dompod
