#include "runtime/seccomp.hpp"
#include "util/logging.hpp"
#include <nlohmann/json.hpp>

namespace dompod {
namespace runtime {

int SeccompManager::load_profile(const nlohmann::json &profile) {
    if (!profile.is_object()) return -1;
    rules_.clear(); default_action_ = profile.value("defaultAction", "SCMP_ACT_ERRNO");
    if (default_action_.empty()) return -1;
    if (profile.contains("syscalls") && !profile["syscalls"].is_array()) return -1;
    if (profile.contains("syscalls")) for (const auto &r : profile["syscalls"]) {
        if (!r.is_object()) return -1;
        SeccompRule rule; rule.action = r.value("action", "SCMP_ACT_ALLOW");
        if (rule.action.empty() || (r.contains("names") && !r["names"].is_array())) return -1;
        if (r.contains("names")) rule.syscalls = r["names"].get<std::vector<std::string>>();
        if (rule.syscalls.empty()) continue;
        rules_.push_back(std::move(rule));
    } return 0;
}
int SeccompManager::load_default_profile() { default_action_ = "SCMP_ACT_ERRNO"; rules_.clear(); return 0; }
int SeccompManager::apply() { return default_action_.empty() ? -1 : 0; }
int SeccompManager::reset() { rules_.clear(); default_action_.clear(); return 0; }

} // namespace runtime
} // namespace dompod
