#ifndef DOMTEX_PLUGINS_PLUGIN_LOADER_H
#define DOMTEX_PLUGINS_PLUGIN_LOADER_H

#include <string>
#include <vector>
#include <memory>
#include <functional>

namespace domtex {

class Engine;

struct LoadedPlugin {
    std::string name;
    std::string version;
    std::string path;
    void* handle = nullptr;
};

class PluginLoader {
public:
    PluginLoader();
    ~PluginLoader();

    // Load a plugin from a shared library path
    bool load(const std::string& path);

    // Unload a plugin by name
    bool unload(const std::string& name);

    // List loaded plugins
    std::vector<LoadedPlugin> loaded_plugins() const;

    // Search for plugins in standard directories
    std::vector<std::string> find_plugins(const std::string& search_path = "");

    // Plugin directory paths
    static std::vector<std::string> plugin_search_paths();

    // Fire lifecycle hooks for all loaded plugins
    void fire_init(Engine& engine);
    void fire_shutdown(Engine& engine);
    void fire_begin_document();
    void fire_end_document();
    void fire_begin_page(int page);
    void fire_end_page(int page);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domtex

#endif
