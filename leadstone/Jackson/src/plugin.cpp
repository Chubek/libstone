#include "dombuild/plugin.h"

#include "dombuild.h"

#include <iostream>
#include <sstream>
#include <utility>

namespace dombuild {

namespace {

std::string plugin_name(const dombuild_plugin_t *plugin) {
    if (!plugin || !plugin->info || !plugin->info->name) {
        return {};
    }
    return plugin->info->name;
}

std::string severity_name(int severity) {
    switch (severity) {
        case DOMBUILD_SEVERITY_INFO:
            return "info";
        case DOMBUILD_SEVERITY_WARNING:
            return "warning";
        case DOMBUILD_SEVERITY_ERROR:
            return "error";
        case DOMBUILD_SEVERITY_CRITICAL:
            return "critical";
        default:
            return "log";
    }
}

} // namespace

PluginManager::PluginManager() {
    host_api_.api_version = DOMBUILD_HOST_API_VERSION;
    host_api_.user_data = this;
    host_api_.log = &PluginManager::host_log;
    host_api_.set_last_error = &PluginManager::host_set_last_error;
    host_api_.status_name = &PluginManager::host_status_name;
}

PluginManager::~PluginManager() {
    unload_all();
}

bool PluginManager::load(const std::string &path) {
    last_error_.clear();

    try {
        PluginLibrary library(path);
        const dombuild_plugin_t *descriptor = library.descriptor();
        const auto name = plugin_name(descriptor);

        if (name.empty()) {
            set_last_error("plugin entry is missing a stable name");
            return false;
        }

        if (has_plugin_named(name)) {
            set_last_error("plugin already loaded: " + name);
            return false;
        }

        if (descriptor->init) {
            const int rc = descriptor->init(&host_api_);
            if (rc != 0) {
                if (last_error_.empty()) {
                    std::ostringstream oss;
                    oss << "plugin init failed for '" << name << "' with status " << rc;
                    set_last_error(oss.str());
                }
                return false;
            }
        }

        LoadedPlugin plugin;
        plugin.path = path;
        plugin.library = std::move(library);
        plugin.descriptor = descriptor;
        plugins_.push_back(std::move(plugin));
        return true;
    } catch (const std::exception &error) {
        set_last_error(error.what());
        return false;
    }
}

bool PluginManager::unload(const std::string &name) {
    for (auto it = plugins_.begin(); it != plugins_.end(); ++it) {
        if (plugin_name(it->descriptor) != name) {
            continue;
        }

        try {
            if (it->descriptor && it->descriptor->shutdown) {
                it->descriptor->shutdown();
            }
        } catch (const std::exception &error) {
            set_last_error(error.what());
            return false;
        } catch (...) {
            set_last_error("plugin shutdown failed");
            return false;
        }

        plugins_.erase(it);
        last_error_.clear();
        return true;
    }

    set_last_error("plugin not loaded: " + name);
    return false;
}

void PluginManager::unload_all() noexcept {
    for (auto it = plugins_.rbegin(); it != plugins_.rend(); ++it) {
        try {
            if (it->descriptor && it->descriptor->shutdown) {
                it->descriptor->shutdown();
            }
        } catch (...) {
        }
    }
    plugins_.clear();
    last_error_.clear();
}

std::size_t PluginManager::count() const noexcept {
    return plugins_.size();
}

bool PluginManager::empty() const noexcept {
    return plugins_.empty();
}

const LoadedPlugin *PluginManager::at(std::size_t index) const noexcept {
    if (index >= plugins_.size()) {
        return nullptr;
    }
    return &plugins_[index];
}

const std::string &PluginManager::last_error() const noexcept {
    return last_error_;
}

void PluginManager::set_last_error(const std::string &message) {
    last_error_ = message;
}

bool PluginManager::has_plugin_named(const std::string &name) const noexcept {
    for (const auto &plugin : plugins_) {
        if (plugin_name(plugin.descriptor) == name) {
            return true;
        }
    }
    return false;
}

void PluginManager::host_log(int severity, const char *message, void *user_data) {
    const char *text = message ? message : "";
    std::cerr << "dombuild plugin [" << severity_name(severity) << "]: " << text << "\n";

    auto *self = static_cast<PluginManager *>(user_data);
    if (self && severity >= DOMBUILD_SEVERITY_ERROR) {
        self->set_last_error(text);
    }
}

void PluginManager::host_set_last_error(const char *message, void *user_data) {
    auto *self = static_cast<PluginManager *>(user_data);
    if (!self) {
        return;
    }
    self->set_last_error(message ? message : "");
}

const char *PluginManager::host_status_name(int status, void *user_data) {
    (void)user_data;
    return dombuild_status_name(status);
}

PluginManager &global_plugin_manager() {
    static PluginManager manager;
    return manager;
}

} // namespace dombuild
