/*
 * cephyrpp_plugin.h — CephyrPP Plugin API
 * ==================================
 *
 * This header defines the interface for writing CephyrPP plugins.
 * Native plugins are ELF64 shared libraries for the running Linux host.
 * The loader checks for this exported function before opening the library:
 *
 *     const cephyrpp_plugin_desc_t *cephyrpp_plugin_get_desc(void);
 *
 * Plugins can extend CephyrPP with:
 *   - Custom directives  (e.g. #my_assert, #embed_binary)
 *   - Custom pragmas     (e.g. #pragma cephyrpp optimize(...))
 *   - Lifecycle hooks    (init / shutdown)
 *
 * ── Writing a Plugin ─────────────────────────────────────────────────
 *
 *   1. Include this header.
 *   2. Implement the handler functions you need.
 *   3. Fill in a cephyrpp_plugin_desc_t struct.
 *   4. Export cephyrpp_plugin_get_desc() returning a pointer to it.
 *   5. Compile as a shared library with -fPIC -shared.
 *
 *   Example:
 *
 *     #include <stdio.h>
 *     #include "cephyrpp_plugin.h"
 *
 *     static int my_directive(cephyrpp_lexer_state_t *ls, cephyrpp_hash_t *ht) {
 *         fprintf(stderr, "Hello from #my_directive!\n");
 *         return 0;  // handled
 *     }
 *
 *     static const char *my_dirs[] = { "my_directive" };
 *     static cephyrpp_plugin_directive_handler_t my_handlers[] = { my_directive };
 *
 *     static cephyrpp_plugin_desc_t desc = {
 *         .info = { "my_plugin", "1.0", "Example plugin" },
 *         .directive_count    = 1,
 *         .directive_names    = my_dirs,
 *         .directive_handlers = my_handlers,
 *     };
 *
 *     CEPHYRPP_PLUGIN_EXPORT const cephyrpp_plugin_desc_t* CEPHYRPP_PLUGIN_CALL
 *     cephyrpp_plugin_get_desc(void) { return &desc; }
 *
 * A .lua file in the same plugin directory is a CCAMR chunk. The host sets
 * `kind` ("directive", "pragma", or "include"), `name`, and `line` for each
 * dispatch. Return a string to emit replacement text, or nil to fall through.
 * The directory is selected with --plugin-dir for cephyrpp, plugin_dir under
 * [preprocess] for Cephyr, or CEPHYR_PP_PLUGIN_DIR for either command.
 */

#ifndef CEPHYRPP_PLUGIN_H
#define CEPHYRPP_PLUGIN_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── forward declarations ──────────────────────────────────────────── */

/*
 * Opaque pointers to CephyrPP internal types.  Plugins receive these
 * from the framework and pass them back to handler functions.
 * The actual struct definitions are in cephyrpp_priv.h (not needed
 * by plugin authors unless they want to access internals).
 */
#ifndef CEPHYRPP_PRIV_H
typedef struct cephyrpp_lexer_state_s cephyrpp_lexer_state_t;
typedef struct cephyrpp_hash_s        cephyrpp_hash_t;
#endif

/* ── plugin info ──────────────────────────────────────────────────── */

typedef struct {
    const char *name;           /* human-readable plugin name */
    const char *version;        /* semantic version string */
    const char *description;    /* short description */
    const char *author;         /* optional */
    const char *license;        /* optional */
} cephyrpp_plugin_info_t;

/* ── handler types ─────────────────────────────────────────────────── */

/*
 * Directive handler.
 *   ls  — lexer state (input, output, current token, flags)
 *   ht  — macro hash table (for lookup, not usually for modification)
 *   Returns 0 if the directive was handled, nonzero to fall through
 *   to the built-in handler (or to the next plugin).
 */
typedef int (*cephyrpp_plugin_directive_handler_t)(
    cephyrpp_lexer_state_t *ls,
    cephyrpp_hash_t        *ht);

/*
 * Pragma handler.
 *   ls          — lexer state
 *   ht          — macro hash table
 *   pragma_name — the first token after #pragma (e.g. "cephyrpp", "STDC", ...)
 *   Returns 0 if handled, nonzero to fall through.
 */
typedef int (*cephyrpp_plugin_pragma_handler_t)(
    cephyrpp_lexer_state_t *ls,
    cephyrpp_hash_t        *ht,
    const char          *pragma_name);

/*
 * Include handler (intercepts #include).
 *   ls     — lexer state
 *   ht     — macro hash table
 *   path   — the include path (after macro expansion)
 *   angled — 1 if <...>, 0 if "..."
 *   Returns 0 if handled (plugin provided the file content), nonzero
 *   to fall through to the built-in include mechanism.
 */
typedef int (*cephyrpp_plugin_include_handler_t)(
    cephyrpp_lexer_state_t *ls,
    cephyrpp_hash_t        *ht,
    const char          *path,
    int                  angled);

/*
 * Lifecycle hooks.
 *   init     — called once when the plugin is loaded.  Return 0 on
 *              success, nonzero to abort loading.
 *   shutdown — called once when the plugin is unloaded (or cephyrpp exits).
 */
typedef int  (*cephyrpp_plugin_init_fn)(void);
typedef void (*cephyrpp_plugin_shutdown_fn)(void);

/* ── plugin descriptor ─────────────────────────────────────────────── */

/*
 * Each plugin exports one instance of this struct via
 * cephyrpp_plugin_get_desc().  Only the handlers that are provided
 * (non-NULL arrays) will be registered.
 */
typedef struct {
    cephyrpp_plugin_info_t info;

    /* ── directive extension ───────────────────────────────────── */
    int                                  directive_count;
    const char                        **directive_names;
    cephyrpp_plugin_directive_handler_t    *directive_handlers;

    /* ── pragma extension ──────────────────────────────────────── */
    int                                  pragma_count;
    const char                        **pragma_names;
    cephyrpp_plugin_pragma_handler_t       *pragma_handlers;

    /* ── include extension ─────────────────────────────────────── */
    cephyrpp_plugin_include_handler_t       include_handler;

    /* ── lifecycle ──────────────────────────────────────────────── */
    cephyrpp_plugin_init_fn                 init;
    cephyrpp_plugin_shutdown_fn             shutdown;

} cephyrpp_plugin_desc_t;

/* Host helpers available to opaque plugin handlers. */
int cephyrpp_plugin_next_token(cephyrpp_lexer_state_t *ls);
const char *cephyrpp_plugin_current_token_name(const cephyrpp_lexer_state_t *ls);
int cephyrpp_plugin_current_token_type(const cephyrpp_lexer_state_t *ls);
long cephyrpp_plugin_current_line(const cephyrpp_lexer_state_t *ls);
int cephyrpp_plugin_emit_text(cephyrpp_lexer_state_t *ls, const char *text);
int cephyrpp_plugin_consume_line(cephyrpp_lexer_state_t *ls);
int cephyrpp_plugin_mark_once(cephyrpp_lexer_state_t *ls);

int  cephyrpp_plugin_load_dir(const char *dir_path);
void cephyrpp_plugin_unload_all(void);

/* ── symbol export helper ──────────────────────────────────────────── */

/*
 * Use CEPHYRPP_PLUGIN_EXPORT for the plugin entry point.  This ensures
 * extern "C" linkage and proper visibility on all platforms.
 *
 * The macro controls visibility; C++ definitions also need C linkage.
 */
#ifndef CEPHYRPP_PLUGIN_EXPORT
#  ifdef _WIN32
#    define CEPHYRPP_PLUGIN_EXPORT __declspec(dllexport)
#  else
#    define CEPHYRPP_PLUGIN_EXPORT __attribute__((visibility("default")))
#  endif
#endif

#ifndef CEPHYRPP_PLUGIN_CALL
#  ifdef _MSC_VER
#    define CEPHYRPP_PLUGIN_CALL __cdecl
#  else
#    define CEPHYRPP_PLUGIN_CALL
#  endif
#endif

/*
 * The one required export from every plugin:
 *
 *   CEPHYRPP_PLUGIN_EXPORT const cephyrpp_plugin_desc_t* CEPHYRPP_PLUGIN_CALL
 *   cephyrpp_plugin_get_desc(void);
 */

#ifdef __cplusplus
}
#endif

#endif /* CEPHYRPP_PLUGIN_H */
