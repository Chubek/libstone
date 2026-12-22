#include "../../plugins/plugin_api.h"

static int init(QuoTeXState* state) {
    quotex_state_set_aux(state, "plugin.bibliography-index", "enabled");
    return 0;
}

static int shutdown(QuoTeXState* state) {
    quotex_state_log(state, "bibliography-index plugin shutdown");
    return 0;
}

static int begin_document(QuoTeXState* state) {
    quotex_state_set_aux(state, "bib.key", "smith2024");
    return 0;
}

static int end_document(QuoTeXState* state) {
    quotex_state_warn(state, "bibliography index complete");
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
    {"bibliography-index", "0.1.0", "QuoTeX", "Tag bibliography keys", QUOTEX_PLUGIN_API_VERSION},
    init, shutdown, begin_document, end_document, begin_page, end_page
};

const QuoTeXPluginEntry* quotex_plugin_get_entry(void) {
    return &entry;
}
