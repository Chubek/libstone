#include "../../plugins/plugin_api.h"

static int init(QuoTeXState* state) {
    quotex_state_set_aux(state, "plugin.project-manifest", "enabled");
    return 0;
}

static int shutdown(QuoTeXState* state) {
    quotex_state_log(state, "project-manifest plugin shutdown");
    return 0;
}

static int begin_document(QuoTeXState* state) {
    quotex_state_set_aux(state, "project.name", "quotex-salvo");
    quotex_state_set_aux(state, "project.version", "2026.08");
    return 0;
}

static int end_document(QuoTeXState* state) {
    quotex_state_warn(state, "project manifest finalized");
    return 0;
}

static int begin_page(QuoTeXState* state, int page) {
    (void)state;
    (void)page;
    return 0;
}

static int end_page(QuoTeXState* state, int page) {
    (void)state;
    (void)page;
    return 0;
}

static const QuoTeXPluginEntry entry = {
    {"project-manifest", "0.1.0", "QuoTeX", "Store project metadata", QUOTEX_PLUGIN_API_VERSION},
    init, shutdown, begin_document, end_document, begin_page, end_page
};

const QuoTeXPluginEntry* quotex_plugin_get_entry(void) {
    return &entry;
}
