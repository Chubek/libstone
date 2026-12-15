#include "../../../domimpl/domtex/plugins/plugin_api.h"

static int init(DOMTeXState* state) {
    domtex_state_set_aux(state, "plugin.page-stamp", "enabled");
    return 0;
}

static int shutdown(DOMTeXState* state) {
    domtex_state_log(state, "page-stamp plugin shutdown");
    return 0;
}

static int begin_document(DOMTeXState* state) {
    domtex_state_set_aux(state, "document.stamp", "prepared");
    return 0;
}

static int end_document(DOMTeXState* state) {
    domtex_state_log(state, "page-stamp plugin end document");
    return 0;
}

static int begin_page(DOMTeXState* state, int page) {
    (void)page;
    domtex_state_set_aux(state, "page.stamp", "draft");
    return 0;
}

static int end_page(DOMTeXState* state, int page) {
    (void)page;
    domtex_state_warn(state, "page stamp complete");
    return 0;
}

static const DOMTeXPluginEntry entry = {
    {"page-stamp", "0.1.0", "DOMTeX", "Attach a page stamp marker", DOMTEX_PLUGIN_API_VERSION},
    init, shutdown, begin_document, end_document, begin_page, end_page
};

const DOMTeXPluginEntry* domtex_plugin_get_entry(void) {
    return &entry;
}
