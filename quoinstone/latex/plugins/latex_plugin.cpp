#include "../../plugins/plugin_api.h"

namespace {

int init(DOMTeXState* state) {
    domtex_state_set_aux(state, "latex.mode", "enabled");
    return 0;
}

int shutdown(DOMTeXState*) { return 0; }
int begin_document(DOMTeXState* state) {
    domtex_state_log(state, "LaTeX compatibility document started");
    return 0;
}
int end_document(DOMTeXState*) { return 0; }
int begin_page(DOMTeXState*, int) { return 0; }
int end_page(DOMTeXState*, int) { return 0; }

const DOMTeXPluginEntry entry = {
    {"latex", "0.1.0", "DOMTeX", "LaTeX compatibility hooks", DOMTEX_PLUGIN_API_VERSION},
    init, shutdown, begin_document, end_document, begin_page, end_page
};

}

extern "C" const DOMTeXPluginEntry* domtex_plugin_get_entry() {
    return &entry;
}
