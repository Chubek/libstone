#include "../../../domimpl/domtex/plugins/plugin_api.h"

static int init(DOMTeXState* state) {
    domtex_state_set_aux(state, "plugin.running-heads", "enabled");
    return 0;
}

static int shutdown(DOMTeXState* state) {
    domtex_state_log(state, "running-heads plugin shutdown");
    return 0;
}

static int begin_document(DOMTeXState* state) {
    domtex_state_log(state, "running-heads plugin begin document");
    return 0;
}

static int end_document(DOMTeXState* state) {
    domtex_state_log(state, "running-heads plugin end document");
    return 0;
}

static int begin_page(DOMTeXState* state, int page) {
    (void)page;
    domtex_state_set_aux(state, "page.header", "running");
    return 0;
}

static int end_page(DOMTeXState* state, int page) {
    (void)page;
    domtex_state_set_aux(state, "page.footer", "running");
    return 0;
}

static const DOMTeXPluginEntry entry = {
    {"running-heads", "0.1.0", "DOMTeX", "Set simple running head state", DOMTEX_PLUGIN_API_VERSION},
    init, shutdown, begin_document, end_document, begin_page, end_page
};

const DOMTeXPluginEntry* domtex_plugin_get_entry(void) {
    return &entry;
}
