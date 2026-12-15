#include "../../../domimpl/domtex/plugins/plugin_api.h"

static int init(DOMTeXState* state) {
    domtex_state_set_aux(state, "plugin.margin-notes", "enabled");
    return 0;
}

static int shutdown(DOMTeXState* state) {
    domtex_state_log(state, "margin-notes plugin shutdown");
    return 0;
}

static int begin_document(DOMTeXState* state) {
    domtex_state_set_aux(state, "notes.mode", "margin");
    return 0;
}

static int end_document(DOMTeXState* state) {
    domtex_state_log(state, "margin-notes plugin end document");
    return 0;
}

static int begin_page(DOMTeXState* state, int page) {
    (void)page;
    domtex_state_set_aux(state, "notes.page", "open");
    return 0;
}

static int end_page(DOMTeXState* state, int page) {
    (void)page;
    domtex_state_error(state, "margin note pass finished");
    return 0;
}

static const DOMTeXPluginEntry entry = {
    {"margin-notes", "0.1.0", "DOMTeX", "Track a margin note pass", DOMTEX_PLUGIN_API_VERSION},
    init, shutdown, begin_document, end_document, begin_page, end_page
};

const DOMTeXPluginEntry* domtex_plugin_get_entry(void) {
    return &entry;
}
