#include "../../plugins/plugin_api.h"

static int init(QuoTeXState* state) {
    quotex_state_set_aux(state, "plugin.margin-notes", "enabled");
    return 0;
}

static int shutdown(QuoTeXState* state) {
    quotex_state_log(state, "margin-notes plugin shutdown");
    return 0;
}

static int begin_document(QuoTeXState* state) {
    quotex_state_set_aux(state, "notes.mode", "margin");
    return 0;
}

static int end_document(QuoTeXState* state) {
    quotex_state_log(state, "margin-notes plugin end document");
    return 0;
}

static int begin_page(QuoTeXState* state, int page) {
    (void)page;
    quotex_state_set_aux(state, "notes.page", "open");
    return 0;
}

static int end_page(QuoTeXState* state, int page) {
    (void)page;
    quotex_state_error(state, "margin note pass finished");
    return 0;
}

static const QuoTeXPluginEntry entry = {
    {"margin-notes", "0.1.0", "QuoTeX", "Track a margin note pass", QUOTEX_PLUGIN_API_VERSION},
    init, shutdown, begin_document, end_document, begin_page, end_page
};

const QuoTeXPluginEntry* quotex_plugin_get_entry(void) {
    return &entry;
}
