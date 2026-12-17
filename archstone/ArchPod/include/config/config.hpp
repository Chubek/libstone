#ifndef DOMPOD_CONFIG_CONFIG_HPP
#define DOMPOD_CONFIG_CONFIG_HPP

#include <string>
#include <map>
#include <toml++/toml.hpp>

namespace dompod {
namespace config {

struct DompodConfig {
    std::string data_root = "/var/lib/dompod";
    std::string run_root = "/run/dompod";
    std::string plugin_dir = "/usr/lib/dompod/plugins";
    std::string lua_dir = "/usr/lib/dompod/lua";
    std::string default_runtime = "dompod";
    bool rootless = false;
    std::map<std::string, std::string> registries;

    static DompodConfig load(const std::string &path);
    static DompodConfig load_default();
};

} // namespace config
} // namespace dompod

#endif
