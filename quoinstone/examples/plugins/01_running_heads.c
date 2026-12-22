#include "../../plugins/plugin_api.h"

static int init(QuoTeXState* state) {
    quotex_state_set_aux(state, "plugin.running-heads", "enabled");
    return 0;
}

static int shutdown(QuoTeXState* state) {
    quotex_state_log(state, "running-heads plugin shutdown");
    return 0;
}

static int begin_document(QuoTeXState* state) {
    quotex_state_log(state, "running-heads plugin begin document");
    return 0;
}

static int end_document(QuoTeXState* state) {
    quotex_state_log(state, "running-heads plugin end document");
    return 0;
}

static int begin_page(QuoTeXState* state, int page) {
    (void)page;
    quotex_state_set_aux(state, "page.header", "running");
    return 0;
}

static int end_page(QuoTeXState* state, int page) {
    (void)page;
    quotex_state_set_aux(state, "page.footer", "running");
    return 0;
}

static const QuoTeXPluginEntry entry = {
    {"running-heads", "0.1.0", "QuoTeX", "Set simple running head state", QUOTEX_PLUGIN_API_VERSION},
    init, shutdown, begin_document, end_document, begin_page, end_page
};

const QuoTeXPluginEntry* quotex_plugin_get_entry(void) {
    return &entry;
}
