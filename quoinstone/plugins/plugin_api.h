#ifndef DOMTEX_PLUGINS_PLUGIN_API_H
#define DOMTEX_PLUGINS_PLUGIN_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ═══════════════════════════════════════════════════════════════════
//  DOMTeX Plugin C API
// ═══════════════════════════════════════════════════════════════════

#define DOMTEX_PLUGIN_API_VERSION 1

typedef struct DOMTeXState {
    int reserved;
} DOMTeXState;

// Plugin info structure
typedef struct {
    const char* name;
    const char* version;
    const char* author;
    const char* description;
    int api_version;
} DOMTeXPluginInfo;

// Plugin lifecycle functions
typedef int (*domtex_plugin_init_fn)(DOMTeXState* state);
typedef int (*domtex_plugin_shutdown_fn)(DOMTeXState* state);

// Plugin hooks
typedef int (*domtex_plugin_begin_doc_fn)(DOMTeXState* state);
typedef int (*domtex_plugin_end_doc_fn)(DOMTeXState* state);
typedef int (*domtex_plugin_begin_page_fn)(DOMTeXState* state, int page);
typedef int (*domtex_plugin_end_page_fn)(DOMTeXState* state, int page);

// Plugin entry point — must be exported by the shared library
typedef struct {
    DOMTeXPluginInfo info;
    domtex_plugin_init_fn init;
    domtex_plugin_shutdown_fn shutdown;
    domtex_plugin_begin_doc_fn begin_document;
    domtex_plugin_end_doc_fn end_document;
    domtex_plugin_begin_page_fn begin_page;
    domtex_plugin_end_page_fn end_page;
} DOMTeXPluginEntry;

// Retrieve the plugin entry point
typedef const DOMTeXPluginEntry* (*domtex_plugin_get_entry_fn)(void);

// State accessors for plugins
void domtex_state_set_aux(DOMTeXState* state, const char* key, const char* value);
const char* domtex_state_get_aux(DOMTeXState* state, const char* key);
void domtex_state_log(DOMTeXState* state, const char* message);
void domtex_state_warn(DOMTeXState* state, const char* message);
void domtex_state_error(DOMTeXState* state, const char* message);

#ifdef __cplusplus
}
#endif

#endif // DOMTEX_PLUGINS_PLUGIN_API_H
