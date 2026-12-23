#include "DOMBuild-Plugin.h"

#include "dombuild.h"

#include <sstream>

namespace {

const dombuild_host_api_t *g_host = nullptr;

const dombuild_plugin_info_t kPluginInfo = {
    DOMBUILD_PLUGIN_API_VERSION,
    "status-report",
    "1.0.0",
    "Reports the active DOMBuild status code names through the host logger.",
    "Domweave",
    "MIT"
};

void log_status(int status) {
    if (g_host == nullptr || g_host->log == nullptr || g_host->status_name == nullptr) {
        return;
    }

    std::ostringstream line;
    line << "status-report: " << status << " => " << g_host->status_name(status, g_host->user_data);
    const auto text = line.str();
    g_host->log(DOMBUILD_SEVERITY_INFO, text.c_str(), g_host->user_data);
}

int status_report_init(const dombuild_host_api_t *host) {
    if (host == nullptr || host->api_version != DOMBUILD_HOST_API_VERSION || host->log == nullptr) {
        return DOMBUILD_INVALID_ARGUMENT;
    }

    if (host->status_name == nullptr) {
        if (host->set_last_error != nullptr) {
            host->set_last_error("status-report plugin requires host->status_name", host->user_data);
        }
        return DOMBUILD_INVALID_ARGUMENT;
    }

    g_host = host;
    log_status(DOMBUILD_OK);
    log_status(DOMBUILD_INVALID_ARGUMENT);
    log_status(DOMBUILD_PARSE_ERROR);
    log_status(DOMBUILD_SEMANTIC_ERROR);
    log_status(DOMBUILD_EXECUTION_FAILED);
    log_status(DOMBUILD_CACHE_ERROR);
    log_status(DOMBUILD_HERMETIC_VIOLATION);
    log_status(DOMBUILD_INTERNAL_ERROR);
    return DOMBUILD_OK;
}

void status_report_shutdown() {
    if (g_host != nullptr && g_host->log != nullptr) {
        g_host->log(DOMBUILD_SEVERITY_INFO, "status-report plugin shutting down", g_host->user_data);
    }
    g_host = nullptr;
}

const dombuild_plugin_t kPlugin = {
    &kPluginInfo,
    &status_report_init,
    &status_report_shutdown,
    nullptr
};

} // namespace

DOMBUILD_PLUGIN_EXPORT const dombuild_plugin_t *dombuild_plugin_entry(void) {
    return &kPlugin;
}
