#ifndef DOMPOD_RUNTIME_HOOKS_HPP
#define DOMPOD_RUNTIME_HOOKS_HPP

#include <string>
#include <vector>
#include <nlohmann/json_fwd.hpp>

namespace dompod {
namespace runtime {

struct Hook {
    std::string path;
    std::vector<std::string> args;
    std::vector<std::string> env;
    int timeout_seconds = 30;
};

class HookRunner {
public:
    int run_hooks(const std::string &stage,
                  const std::vector<Hook> &hooks,
                  const nlohmann::json &state);
    int run_plugin_hooks(const std::string &stage,
                         const std::string &container_id,
                         const std::string &bundle_path);

private:
    int execute(const Hook &hook, const nlohmann::json &state);
};

} // namespace runtime
} // namespace dompod

#endif
