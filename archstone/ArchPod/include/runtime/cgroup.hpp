#ifndef DOMPOD_RUNTIME_CGROUP_HPP
#define DOMPOD_RUNTIME_CGROUP_HPP

#include <string>
#include <cstdint>

namespace dompod {
namespace runtime {

struct CgroupLimits {
    int64_t cpu_shares = -1;
    int64_t cpu_quota = -1;
    int64_t cpu_period = 100000;
    std::string cpuset_cpus;
    int64_t memory_limit = -1;
    int64_t memory_swap = -1;
    int64_t pids_limit = -1;
};

class CgroupManager {
public:
    CgroupManager(const std::string &container_id, const CgroupLimits &limits);
    int apply();
    int remove();
    bool is_cgroup_v2();

private:
    std::string container_id_;
    CgroupLimits limits_;
    bool v2_;
    std::string cgroup_path_;
    int write_control(const std::string &subsystem, const std::string &key,
                      const std::string &value);
};

} // namespace runtime
} // namespace dompod

#endif
