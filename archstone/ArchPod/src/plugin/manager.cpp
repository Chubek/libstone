#include "util/logging.hpp"
#include <string>
#include <vector>
#include <map>

namespace dompod {
namespace plugin {

class PluginManager {
public:
    int load_all() {
        auto logger = util::get_logger("plugin");
        logger->info("Loading all plugins");
        return 0;
    }

    int execute_hook(const std::string &hook_name, void *context) {
        auto logger = util::get_logger("plugin");
        logger->info("Executing hook: {}", hook_name);
        return 0;
    }

private:
    std::vector<void *> loaded_plugins_;
    std::map<std::string, std::vector<void *>> hook_registry_;
};

} // namespace plugin
} // namespace dompod
