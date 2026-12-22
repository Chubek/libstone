#include "../../../domimpl/domtex/plugins/plugin_api.h"

static int init(DOMTeXState* state) {
    domtex_state_set_aux(state, "plugin.project-manifest", "enabled");
    return 0;
}

static int shutdown(DOMTeXState* state) {
    domtex_state_log(state, "project-manifest plugin shutdown");
    return 0;
}

static int begin_document(DOMTeXState* state) {
    domtex_state_set_aux(state, "project.name", "domtex-salvo");
    domtex_state_set_aux(state, "project.version", "2026.08");
    return 0;
}

static int end_document(DOMTeXState* state) {
    domtex_state_warn(state, "project manifest finalized");
    return 0;
}

static int begin_page(DOMTeXState* state, int page) {
    (void)state;
    (void)page;
    return 0;
}

static int end_page(DOMTeXState* state, int page) {
    (void)state;
    (void)page;
    return 0;
}

static const DOMTeXPluginEntry entry = {
    {"project-manifest", "0.1.0", "DOMTeX", "Store project metadata", DOMTEX_PLUGIN_API_VERSION},
    init, shutdown, begin_document, end_document, begin_page, end_page
};

const DOMTeXPluginEntry* domtex_plugin_get_entry(void) {
    return &entry;
}
