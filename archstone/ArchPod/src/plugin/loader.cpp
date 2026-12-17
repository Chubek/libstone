#include "util/logging.hpp"
#include <dynalo/dynalo.hpp>
#include <string>
#include <vector>
#include <filesystem>

namespace dompod {
namespace plugin {

class PluginLoader {
public:
    std::vector<std::string> discover(const std::string &dir) {
        auto logger = util::get_logger("plugin");
        std::vector<std::string> plugins;
        if (!std::filesystem::exists(dir)) return plugins;
        for (const auto &entry : std::filesystem::directory_iterator(dir)) {
            if (entry.path().extension() == ".so") {
                plugins.push_back(entry.path().string());
            }
        }
        logger->info("Discovered {} plugins in {}", plugins.size(), dir);
        return plugins;
    }

    void *load(const std::string &path) {
        auto logger = util::get_logger("plugin");
        logger->info("Loading plugin: {}", path);
        return nullptr;
    }

    int unload(void *handle) {
        return 0;
    }
};

} // namespace plugin
} // namespace dompod
