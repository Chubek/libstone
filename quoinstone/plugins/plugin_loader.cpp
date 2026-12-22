#include "plugin_loader.h"
#include "plugin_api.h"
#include <dynalo/dynalo.hpp>
#include <filesystem>
#include <algorithm>
#include <unordered_map>
#include <memory>
#include <utility>
#include <new>

namespace quotex {

namespace {

void safe_close(dynalo::native::handle handle) noexcept {
    if (handle == dynalo::native::invalid_handle()) return;
    try {
        dynalo::close(handle);
    } catch (...) {
    }
}

} // namespace

struct PluginLoader::Impl {
    struct RuntimePlugin {
        LoadedPlugin meta;
        dynalo::native::handle handle = dynalo::native::invalid_handle();
        const QuoTeXPluginEntry* entry = nullptr;
        std::unique_ptr<QuoTeXState> state;
        bool initialized = false;

        RuntimePlugin() = default;
        RuntimePlugin(const RuntimePlugin&) = delete;
        RuntimePlugin& operator=(const RuntimePlugin&) = delete;
        RuntimePlugin(RuntimePlugin&& other) noexcept
            : meta(std::move(other.meta)), handle(std::exchange(other.handle, dynalo::native::invalid_handle())),
              entry(std::exchange(other.entry, nullptr)), state(std::move(other.state)),
              initialized(std::exchange(other.initialized, false)) {}
        RuntimePlugin& operator=(RuntimePlugin&& other) noexcept {
            if (this != &other) {
                this->~RuntimePlugin();
                new (this) RuntimePlugin(std::move(other));
            }
            return *this;
        }

        ~RuntimePlugin() {
            if (entry && entry->shutdown && state && initialized) {
                (void)entry->shutdown(state.get());
            }
            safe_close(handle);
        }
    };

    std::vector<RuntimePlugin> plugins;
};

PluginLoader::PluginLoader() : impl_(std::make_unique<Impl>()) {}
PluginLoader::~PluginLoader() = default;

bool PluginLoader::load(const std::string& path) {
    if (path.empty() || !std::filesystem::is_regular_file(path)) return false;
    auto name = std::filesystem::path(path).stem().string();
    for (const auto& p : impl_->plugins) {
        if (p.meta.path == path || p.meta.name == name) return false;
    }

    dynalo::native::handle handle = dynalo::open(path);
    try {
        auto get_entry = dynalo::get_function<const QuoTeXPluginEntry*(void)>(handle, "quotex_plugin_get_entry");
        const QuoTeXPluginEntry* entry = get_entry ? get_entry() : nullptr;
        if (!entry || entry->info.api_version != QUOTEX_PLUGIN_API_VERSION) {
            safe_close(handle);
            return false;
        }

        Impl::RuntimePlugin runtime;
        runtime.meta = {entry->info.name ? entry->info.name : name,
                        entry->info.version ? entry->info.version : "0.1.0",
                        path,
                        handle};
        runtime.handle = std::exchange(handle, dynalo::native::invalid_handle());
        runtime.entry = entry;
        runtime.state = std::make_unique<QuoTeXState>();
        if (runtime.entry->init) {
            if (runtime.entry->init(runtime.state.get()) != 0) {
                return false;
            }
            runtime.initialized = true;
        }
        impl_->plugins.push_back(std::move(runtime));
    } catch (...) {
        safe_close(handle);
        return false;
    }
    return true;
}

bool PluginLoader::unload(const std::string& name) {
    auto old = impl_->plugins.size();
    impl_->plugins.erase(std::remove_if(impl_->plugins.begin(), impl_->plugins.end(),
                                        [&](const Impl::RuntimePlugin& p) {
                                            if (p.meta.name != name) return false;
                                            return true;
                                        }),
                         impl_->plugins.end());
    return impl_->plugins.size() != old;
}

std::vector<LoadedPlugin> PluginLoader::loaded_plugins() const {
    std::vector<LoadedPlugin> out;
    for (const auto& plugin : impl_->plugins) out.push_back(plugin.meta);
    return out;
}

std::vector<std::string> PluginLoader::find_plugins(const std::string& search_path) {
    std::vector<std::string> result;
    if (search_path.empty()) return result;
    if (!std::filesystem::is_directory(search_path)) return result;
    for (const auto& entry : std::filesystem::directory_iterator(search_path)) {
        if (entry.is_regular_file()) result.push_back(entry.path().string());
    }
    return result;
}

std::vector<std::string> PluginLoader::plugin_search_paths() {
    return {"/usr/lib/quotex/plugins", "/usr/local/lib/quotex/plugins",
            "~/.quotex/plugins"};
}

void PluginLoader::fire_init(Engine& engine) {
    (void)engine;
    for (auto& plugin : impl_->plugins) {
        if (plugin.entry && plugin.entry->init && plugin.state) {
            if (!plugin.initialized && plugin.entry->init(plugin.state.get()) == 0) {
                plugin.initialized = true;
            }
        }
    }
}

void PluginLoader::fire_shutdown(Engine& engine) {
    (void)engine;
    for (auto& plugin : impl_->plugins) {
        if (plugin.entry && plugin.entry->shutdown && plugin.state) {
            (void)plugin.entry->shutdown(plugin.state.get());
            plugin.initialized = false;
        }
        safe_close(plugin.handle);
        plugin.handle = dynalo::native::invalid_handle();
    }
}

void PluginLoader::fire_begin_document() {
    for (auto& plugin : impl_->plugins) {
        if (plugin.entry && plugin.entry->begin_document && plugin.state) {
            (void)plugin.entry->begin_document(plugin.state.get());
        }
    }
}

void PluginLoader::fire_end_document() {
    for (auto& plugin : impl_->plugins) {
        if (plugin.entry && plugin.entry->end_document && plugin.state) {
            (void)plugin.entry->end_document(plugin.state.get());
        }
    }
}

void PluginLoader::fire_begin_page(int page) {
    for (auto& plugin : impl_->plugins) {
        if (plugin.entry && plugin.entry->begin_page && plugin.state) {
            (void)plugin.entry->begin_page(plugin.state.get(), page);
        }
    }
}

void PluginLoader::fire_end_page(int page) {
    for (auto& plugin : impl_->plugins) {
        if (plugin.entry && plugin.entry->end_page && plugin.state) {
            (void)plugin.entry->end_page(plugin.state.get(), page);
        }
    }
}

} // namespace quotex
