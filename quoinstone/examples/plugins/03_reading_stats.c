#include "../../plugins/plugin_api.h"

static int init(QuoTeXState* state) {
    quotex_state_set_aux(state, "plugin.reading-stats", "enabled");
    return 0;
}

static int shutdown(QuoTeXState* state) {
    quotex_state_log(state, "reading-stats plugin shutdown");
    return 0;
}

static int begin_document(QuoTeXState* state) {
    quotex_state_set_aux(state, "stats.words", "0");
    quotex_state_set_aux(state, "stats.pages", "0");
    return 0;
}

static int end_document(QuoTeXState* state) {
    quotex_state_log(state, "reading stats finalized");
    return 0;
}

static int begin_page(QuoTeXState* state, int page) {
    (void)page;
    quotex_state_set_aux(state, "stats.current-page", "1");
    return 0;
}

static int end_page(QuoTeXState* state, int page) {
    (void)page;
    return 0;
}

static const QuoTeXPluginEntry entry = {
    {"reading-stats", "0.1.0", "QuoTeX", "Collect simple document stats", QUOTEX_PLUGIN_API_VERSION},
    init, shutdown, begin_document, end_document, begin_page, end_page
};

const QuoTeXPluginEntry* quotex_plugin_get_entry(void) {
    return &entry;
}
