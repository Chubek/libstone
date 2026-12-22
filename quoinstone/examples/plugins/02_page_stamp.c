#include "../../plugins/plugin_api.h"

static int init(QuoTeXState* state) {
    quotex_state_set_aux(state, "plugin.page-stamp", "enabled");
    return 0;
}

static int shutdown(QuoTeXState* state) {
    quotex_state_log(state, "page-stamp plugin shutdown");
    return 0;
}

static int begin_document(QuoTeXState* state) {
    quotex_state_set_aux(state, "document.stamp", "prepared");
    return 0;
}

static int end_document(QuoTeXState* state) {
    quotex_state_log(state, "page-stamp plugin end document");
    return 0;
}

static int begin_page(QuoTeXState* state, int page) {
    (void)page;
    quotex_state_set_aux(state, "page.stamp", "draft");
    return 0;
}

static int end_page(QuoTeXState* state, int page) {
    (void)page;
    quotex_state_warn(state, "page stamp complete");
    return 0;
}

static const QuoTeXPluginEntry entry = {
    {"page-stamp", "0.1.0", "QuoTeX", "Attach a page stamp marker", QUOTEX_PLUGIN_API_VERSION},
    init, shutdown, begin_document, end_document, begin_page, end_page
};

const QuoTeXPluginEntry* quotex_plugin_get_entry(void) {
    return &entry;
}
