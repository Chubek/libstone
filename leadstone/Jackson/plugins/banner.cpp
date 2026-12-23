#include "DOMBuild-Plugin.h"

#include "dombuild.h"

namespace {

const dombuild_host_api_t *g_host = nullptr;

const dombuild_plugin_info_t kPluginInfo = {
    DOMBUILD_PLUGIN_API_VERSION,
    "banner",
    "1.0.0",
    "Logs a banner when DOMBuild loads or unloads the plugin.",
    "Domweave",
    "MIT"
};

int banner_init(const dombuild_host_api_t *host) {
    if (host == nullptr || host->api_version != DOMBUILD_HOST_API_VERSION || host->log == nullptr) {
        return DOMBUILD_INVALID_ARGUMENT;
    }

    g_host = host;
    g_host->log(DOMBUILD_SEVERITY_INFO, "banner plugin initialized", g_host->user_data);
    return DOMBUILD_OK;
}

void banner_shutdown() {
    if (g_host != nullptr && g_host->log != nullptr) {
        g_host->log(DOMBUILD_SEVERITY_INFO, "banner plugin shutting down", g_host->user_data);
    }
    g_host = nullptr;
}

const dombuild_plugin_t kPlugin = {
    &kPluginInfo,
    &banner_init,
    &banner_shutdown,
    nullptr
};

} // namespace

DOMBUILD_PLUGIN_EXPORT const dombuild_plugin_t *dombuild_plugin_entry(void) {
    return &kPlugin;
}
