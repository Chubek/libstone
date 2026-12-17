#include "runtime/cgroup.hpp"
#include "util/logging.hpp"
#include "util/file.hpp"
#include <fstream>
#include <filesystem>

namespace dompod {
namespace runtime {

CgroupManager::CgroupManager(const std::string &container_id,
                              const CgroupLimits &limits)
    : container_id_(container_id), limits_(limits), v2_(false) {
    v2_ = is_cgroup_v2();
    cgroup_path_ = v2_ ? "/sys/fs/cgroup/system.slice/dompod-" + container_id + ".scope"
                        : "";
}

int CgroupManager::apply() {
    auto logger = util::get_logger("runtime");
    logger->info("Applying cgroup limits for: {}", container_id_);
    if (container_id_.empty()) return -1;
    int rc = 0;
    if (limits_.memory_limit == 0 || limits_.memory_swap == 0 || limits_.pids_limit == 0 ||
        limits_.cpu_quota == 0 || limits_.cpu_period <= 0) return -1;
    if (limits_.memory_limit > 0)
        rc |= write_control("memory", "memory.max", std::to_string(limits_.memory_limit));
    if (limits_.cpu_quota > 0) {
        rc |= write_control("cpu", "cpu.max",
                            std::to_string(limits_.cpu_quota) + " " +
                            std::to_string(limits_.cpu_period));
    }
    if (limits_.pids_limit > 0) {
        rc |= write_control("pids", "pids.max", std::to_string(limits_.pids_limit));
    }
    return rc;
}

int CgroupManager::remove() {
    if (cgroup_path_.empty()) return -1;
    std::error_code ec;
    return std::filesystem::remove(cgroup_path_, ec) && !ec ? 0 : -1;
}

bool CgroupManager::is_cgroup_v2() {
    return util::file_exists("/sys/fs/cgroup/cgroup.controllers");
}

int CgroupManager::write_control(const std::string &subsystem,
                                  const std::string &key,
                                  const std::string &value) {
    std::string path = cgroup_path_ + "/" + key;
    std::ofstream ofs(path);
    ofs << value;
    return ofs.good() ? 0 : -1;
}

} // namespace runtime
} // namespace dompod
