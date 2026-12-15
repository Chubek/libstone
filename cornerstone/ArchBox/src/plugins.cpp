#include "archbox/plugin.h"
#include "runtime.hpp"

#include <objchain/objchain_api.h>

#include <array>
#include <dlfcn.h>
#include <link.h>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace archbox {
namespace {

struct PluginContext {
    Settings &settings;
    const fs::path &project;
    const char *error = nullptr;
};

// Keep callback errors allocation-free, including failures from copying a value.
extern "C" {
static int32_t set_option(void *opaque, uint32_t option, const char *value) noexcept
{
    if (!opaque)
        return ARCHBOX_PLUGIN_INVALID_ARGUMENT;

    auto &context = *static_cast<PluginContext *>(opaque);
    if (context.error)
        return ARCHBOX_PLUGIN_ERROR;

    auto &settings = context.settings;
    try {
        if (!value) {
            context.error = "option value must not be null";
            return ARCHBOX_PLUGIN_INVALID_ARGUMENT;
        }
        std::string_view text(value);
        switch (option) {
        case ARCHBOX_PLUGIN_BACKEND:
            if (text == "namespace" || text == "ebpf") {
                settings.backend = text;
                return ARCHBOX_PLUGIN_OK;
            }
            context.error = "backend must be namespace or ebpf";
            break;
        case ARCHBOX_PLUGIN_NETWORK:
            if (text == "none" || text == "host" || text == "filter") {
                settings.network = text;
                return ARCHBOX_PLUGIN_OK;
            }
            context.error = "network mode must be none, host, or filter";
            break;
        case ARCHBOX_PLUGIN_PROXY:
            settings.proxy = text;
            return ARCHBOX_PLUGIN_OK;
        case ARCHBOX_PLUGIN_VIRTUAL_ENV: {
            fs::path venv(text);
            if (!venv.empty() && venv.is_relative())
                venv = (context.project / venv).lexically_normal();
            settings.virtual_env = std::move(venv);
            return ARCHBOX_PLUGIN_OK;
        }
        case ARCHBOX_PLUGIN_WHITELIST:
        case ARCHBOX_PLUGIN_BLACKLIST:
            if (!text.empty()) {
                auto &addresses = option == ARCHBOX_PLUGIN_WHITELIST
                                  ? settings.whitelist : settings.blacklist;
                addresses.emplace_back(text);
                return ARCHBOX_PLUGIN_OK;
            }
            context.error = "network address must not be empty";
            break;
        case ARCHBOX_PLUGIN_ENVIRONMENT:
            if (const auto equals = text.find('='); equals != 0 && equals != std::string_view::npos) {
                settings.environment.emplace_back(text);
                return ARCHBOX_PLUGIN_OK;
            }
            context.error = "environment entry must use NAME=VALUE";
            break;
        default:
            context.error = "unknown plugin option";
            break;
        }
        return ARCHBOX_PLUGIN_INVALID_ARGUMENT;
    } catch (...) {
        context.error = "could not store plugin option";
        return ARCHBOX_PLUGIN_ERROR;
    }
}
}

void configure_plugin(Settings &settings, const fs::path &path, const fs::path &project)
{
    ObjChainError error{};
    if (objchain_require_exported_function(path.c_str(), ARCHBOX_PLUGIN_ENTRY_POINT, &error) != 0)
        throw std::runtime_error(error.message);

    const auto close_library = [](void *handle) { dlclose(handle); };
    const std::unique_ptr<void, decltype(close_library)> library(
        dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL), close_library);
    if (!library)
        throw std::runtime_error(dlerror());

    dlerror();
    void *symbol = dlsym(library.get(), ARCHBOX_PLUGIN_ENTRY_POINT);
    if (const char *message = dlerror())
        throw std::runtime_error(message);
    if (!symbol)
        throw std::runtime_error(ARCHBOX_PLUGIN_ENTRY_POINT " resolved to null");

    // dlsym searches dependencies as well as the selected library.
    link_map *selected = nullptr;
    if (dlinfo(library.get(), RTLD_DI_LINKMAP, &selected) != 0)
        throw std::runtime_error(dlerror());
    Dl_info info{};
    void *owner = nullptr;
    if (!dladdr1(symbol, &info, &owner, RTLD_DL_LINKMAP) || owner != selected)
        throw std::runtime_error(ARCHBOX_PLUGIN_ENTRY_POINT " resolved outside the selected library");
    const auto configure = reinterpret_cast<archbox_plugin_configure_v1_fn>(symbol);

    PluginContext context{settings, project};
    const archbox_plugin_api_v1 api{ARCHBOX_PLUGIN_ABI_VERSION, sizeof(archbox_plugin_api_v1),
                                  &context, set_option};
    std::array<char, 1024> diagnostic{};
    int32_t status;
    try {
        status = configure(&api, diagnostic.data(), diagnostic.size());
    } catch (const std::exception &error) {
        // Consume any plugin-owned exception before unloading the library.
        throw std::runtime_error(std::string("entry point threw an exception: ") + error.what());
    } catch (...) {
        throw std::runtime_error("entry point threw an unknown exception");
    }
    if (context.error || status != ARCHBOX_PLUGIN_OK) {
        std::string message = context.error ? context.error
            : "entry point returned status " + std::to_string(status);
        diagnostic.back() = '\0';
        if (diagnostic.front())
            message += std::string(": ") + diagnostic.data();
        throw std::runtime_error(message);
    }
}

} // namespace

void apply_native_plugins(Settings &settings, const Paths &paths)
{
    if (settings.plugins.empty())
        return;

    Settings configured = settings;
    for (const auto &name : settings.plugins) {
        fs::path path;
        try {
            path = find_addon(paths, "plugins", name);
            if (path.empty())
                throw std::runtime_error("plugin file not found");
            configure_plugin(configured, path, paths.project);
        } catch (const std::exception &error) {
            std::string message = "native plugin '" + name + "'";
            if (!path.empty())
                message += " (" + path.string() + ")";
            throw std::runtime_error(message + ": " + error.what());
        }
    }
    settings = std::move(configured);
}

} // namespace archbox
