#ifndef QUOTEX_PLUGINS_PLUGIN_API_H
#define QUOTEX_PLUGINS_PLUGIN_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ═══════════════════════════════════════════════════════════════════
//  QuoTeX Plugin C API
// ═══════════════════════════════════════════════════════════════════

#define QUOTEX_PLUGIN_API_VERSION 1

typedef struct QuoTeXState {
    int reserved;
} QuoTeXState;

// Plugin info structure
typedef struct {
    const char* name;
    const char* version;
    const char* author;
    const char* description;
    int api_version;
} QuoTeXPluginInfo;

// Plugin lifecycle functions
typedef int (*quotex_plugin_init_fn)(QuoTeXState* state);
typedef int (*quotex_plugin_shutdown_fn)(QuoTeXState* state);

// Plugin hooks
typedef int (*quotex_plugin_begin_doc_fn)(QuoTeXState* state);
typedef int (*quotex_plugin_end_doc_fn)(QuoTeXState* state);
typedef int (*quotex_plugin_begin_page_fn)(QuoTeXState* state, int page);
typedef int (*quotex_plugin_end_page_fn)(QuoTeXState* state, int page);

// Plugin entry point — must be exported by the shared library
typedef struct {
    QuoTeXPluginInfo info;
    quotex_plugin_init_fn init;
    quotex_plugin_shutdown_fn shutdown;
    quotex_plugin_begin_doc_fn begin_document;
    quotex_plugin_end_doc_fn end_document;
    quotex_plugin_begin_page_fn begin_page;
    quotex_plugin_end_page_fn end_page;
} QuoTeXPluginEntry;

// Retrieve the plugin entry point
typedef const QuoTeXPluginEntry* (*quotex_plugin_get_entry_fn)(void);

// State accessors for plugins
void quotex_state_set_aux(QuoTeXState* state, const char* key, const char* value);
const char* quotex_state_get_aux(QuoTeXState* state, const char* key);
void quotex_state_log(QuoTeXState* state, const char* message);
void quotex_state_warn(QuoTeXState* state, const char* message);
void quotex_state_error(QuoTeXState* state, const char* message);

#ifdef __cplusplus
}
#endif

#endif // QUOTEX_PLUGINS_PLUGIN_API_H
