#ifndef DOMBUILD_PLUGIN_MANAGER_H
#define DOMBUILD_PLUGIN_MANAGER_H

#include "DOMBuild-Plugin.h"

#include <cstddef>
#include <string>
#include <vector>

namespace dombuild {

struct LoadedPlugin {
    std::string path;
    PluginLibrary library;
    const dombuild_plugin_t *descriptor = nullptr;
};

class PluginManager {
public:
    PluginManager();
    ~PluginManager();

    bool load(const std::string &path);
    bool unload(const std::string &name);
    void unload_all() noexcept;

    std::size_t count() const noexcept;
    bool empty() const noexcept;
    const LoadedPlugin *at(std::size_t index) const noexcept;
    const std::string &last_error() const noexcept;

private:
    void set_last_error(const std::string &message);
    bool has_plugin_named(const std::string &name) const noexcept;

    static void host_log(int severity, const char *message, void *user_data);
    static void host_set_last_error(const char *message, void *user_data);
    static const char *host_status_name(int status, void *user_data);

    dombuild_host_api_t host_api_{};
    std::vector<LoadedPlugin> plugins_;
    std::string last_error_;
};

PluginManager &global_plugin_manager();

} // namespace dombuild

#endif // DOMBUILD_PLUGIN_MANAGER_H
