#include "../../../domimpl/domtex/plugins/plugin_api.h"

static int init(DOMTeXState* state) {
    domtex_state_set_aux(state, "plugin.reading-stats", "enabled");
    return 0;
}

static int shutdown(DOMTeXState* state) {
    domtex_state_log(state, "reading-stats plugin shutdown");
    return 0;
}

static int begin_document(DOMTeXState* state) {
    domtex_state_set_aux(state, "stats.words", "0");
    domtex_state_set_aux(state, "stats.pages", "0");
    return 0;
}

static int end_document(DOMTeXState* state) {
    domtex_state_log(state, "reading stats finalized");
    return 0;
}

static int begin_page(DOMTeXState* state, int page) {
    (void)page;
    domtex_state_set_aux(state, "stats.current-page", "1");
    return 0;
}

static int end_page(DOMTeXState* state, int page) {
    (void)page;
    return 0;
}

static const DOMTeXPluginEntry entry = {
    {"reading-stats", "0.1.0", "DOMTeX", "Collect simple document stats", DOMTEX_PLUGIN_API_VERSION},
    init, shutdown, begin_document, end_document, begin_page, end_page
};

const DOMTeXPluginEntry* domtex_plugin_get_entry(void) {
    return &entry;
}
