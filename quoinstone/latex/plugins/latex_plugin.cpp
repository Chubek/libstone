#include "../../plugins/plugin_api.h"

namespace {

int init(QuoTeXState* state) {
    quotex_state_set_aux(state, "latex.mode", "enabled");
    return 0;
}

int shutdown(QuoTeXState*) { return 0; }
int begin_document(QuoTeXState* state) {
    quotex_state_log(state, "LaTeX compatibility document started");
    return 0;
}
int end_document(QuoTeXState*) { return 0; }
int begin_page(QuoTeXState*, int) { return 0; }
int end_page(QuoTeXState*, int) { return 0; }

const QuoTeXPluginEntry entry = {
    {"latex", "0.1.0", "QuoTeX", "LaTeX compatibility hooks", QUOTEX_PLUGIN_API_VERSION},
    init, shutdown, begin_document, end_document, begin_page, end_page
};

}

extern "C" const QuoTeXPluginEntry* quotex_plugin_get_entry() {
    return &entry;
}
