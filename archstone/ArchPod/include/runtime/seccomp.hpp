#ifndef DOMPOD_RUNTIME_SECCOMP_HPP
#define DOMPOD_RUNTIME_SECCOMP_HPP

#include <string>
#include <vector>
#include <nlohmann/json_fwd.hpp>

namespace dompod {
namespace runtime {

struct SeccompRule {
    std::string name;
    std::string action;
    std::vector<std::string> syscalls;
};

class SeccompManager {
public:
    int load_profile(const nlohmann::json &profile);
    int load_default_profile();
    int apply();
    int reset();

private:
    void *ctx_;
    std::vector<SeccompRule> rules_;
    std::string default_action_;
};

} // namespace runtime
} // namespace dompod

#endif
