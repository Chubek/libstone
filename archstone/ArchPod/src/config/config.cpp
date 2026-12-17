#include "config/config.hpp"
#include "util/logging.hpp"
#include "util/file.hpp"
#include <toml++/toml.hpp>

namespace dompod {
namespace config {

DompodConfig DompodConfig::load(const std::string &path) {
    auto logger = util::get_logger("config");
    logger->info("Loading config from: {}", path);
    DompodConfig config;
    try {
        auto tbl = toml::parse_file(path);
        config.data_root = tbl["dompod"]["data_root"].value_or("/var/lib/dompod");
        config.run_root = tbl["dompod"]["run_root"].value_or("/run/dompod");
        config.plugin_dir = tbl["dompod"]["plugin_dir"].value_or("/usr/lib/dompod/plugins");
        config.lua_dir = tbl["dompod"]["lua_dir"].value_or("/usr/lib/dompod/lua");
        auto dom = tbl["dompod"];
        config.default_runtime = dom["default_runtime"].value_or(config.default_runtime);
        config.rootless = dom["rootless"].value_or(false);
        if (auto regs = dom["registries"].as_table()) {
            for (const auto &[k, v] : *regs) if (auto s = v.value<std::string>()) config.registries[std::string(k.str())] = *s;
        }
    } catch (const toml::parse_error &e) {
        logger->warn("Failed to parse config: {}", e.what());
    }
    return config;
}

DompodConfig DompodConfig::load_default() {
    return DompodConfig{};
}

} // namespace config
} // namespace dompod
