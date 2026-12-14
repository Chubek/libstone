#include "archbox/plugin.h"
#include "runtime.hpp"

#include <dynload/dynload.hpp>

#include <array>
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
    auto library = tdyn::Library::open(path.string(),
        TDYN_OPEN_NOW | TDYN_OPEN_LOCAL | TDYN_OPEN_REQUIRE_INSPECT);

    // A native lookup can also resolve data and exports from dependencies.
    // Require a function defined and exported by the selected library itself.
    tdyn_symbol_info_t symbol{};
    tdyn::check(tdyn_library_find_symbol_info(library.get(), ARCHBOX_PLUGIN_ENTRY_POINT,
        TDYN_SYMBOL_TABLE_DYNAMIC, &symbol));
    if (!symbol.exported || symbol.undefined || symbol.kind != TDYN_SYMBOL_FUNCTION)
        throw std::runtime_error(ARCHBOX_PLUGIN_ENTRY_POINT " is not an exported function");
    const auto configure = library.symbol<archbox_plugin_configure_v1_fn>(
        ARCHBOX_PLUGIN_ENTRY_POINT);
    if (!configure)
        throw std::runtime_error(ARCHBOX_PLUGIN_ENTRY_POINT " resolved to null");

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
