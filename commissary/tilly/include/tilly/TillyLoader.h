/*
 * TillyLoader.h - the bundled library catalogue.
 *
 * Tilly programs import named libraries.  The loader owns the catalogue of
 * library sources, the prelude selection, and the alias table populated by
 * `G:Import`.  It does not interpret Lua or resolve user code: it is a
 * deterministic catalogue the executor hands to its host runtime.
 *
 * A module is either a form library (it exports directives) or a symbol pack
 * (it decodes argument tokens).  `path` is the logical dotted name used by
 * `G:Import`; `source` is the module body.
 */
#ifndef TILLY_LOADER_H
#define TILLY_LOADER_H

#include "TillyCore.h"
#include "TillyDiagnostics.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum tilly_module_kind {
    TILLY_MODULE_FORMS = 0,
    TILLY_MODULE_SYMBOL_PACK = 1,
    TILLY_MODULE_SCHEMA = 2,
    TILLY_MODULE_ENGINE = 3
} tilly_module_kind_t;

typedef struct tilly_module {
    size_t struct_size;
    tilly_string_t path;     /* e.g. "std.parsers.peg" */
    tilly_string_t source;   /* module body, borrowed from the catalogue */
    tilly_module_kind_t kind;
    uint32_t flags;
} tilly_module_t;

typedef struct tilly_loader tilly_loader_t;

tilly_loader_t *tilly_loader_create(tilly_diagnostics_t *diagnostics);
void tilly_loader_destroy(tilly_loader_t *loader);

/* Adds a module.  The loader copies the path and takes ownership of a copy of
 * the source.  Duplicate paths are rejected. */
tilly_status_t tilly_loader_add_module(tilly_loader_t *loader, tilly_string_t path,
                                       tilly_string_t source, tilly_module_kind_t kind);
/* Adds every module described by a generated bundle.  The bundle is a NUL
 * terminated C string of the shape produced by `src/bundle.pl`, i.e. Lua
 * source assigning `modules["<path>"] = ...`. */
tilly_status_t tilly_loader_add_bundle(tilly_loader_t *loader, const char *bundle,
                                       size_t size);
/* Adds a symbol pack.  Packs are tried in registration order by the argument
 * decoder. */
tilly_status_t tilly_loader_add_symbol_pack(tilly_loader_t *loader,
                                            tilly_string_t name, tilly_string_t source);

/* Domainlets -------------------------------------------------------------
 *
 * A domainlet is a small, build-generated module imported as
 * `domainlets.<name>`.  Generated domainlets are embedded in the library
 * bundle, so they work without any configuration.  These entry points add
 * external search directories (the TILLY_DOMAINLET_PATH environment variable
 * is a comma-separated list) and load a domainlet on demand. */

/* Replaces the search path.  Entries are comma-separated directories; empty
 * entries are ignored.  Order is preserved. */
tilly_status_t tilly_loader_set_domainlet_path(tilly_loader_t *loader,
                                               tilly_string_t paths);
tilly_status_t tilly_loader_add_domainlet_directory(tilly_loader_t *loader,
                                                    tilly_string_t directory);
size_t tilly_loader_domainlet_directory_count(const tilly_loader_t *loader);
/* Borrowed directory path, or an empty slice when `index` is out of range. */
tilly_string_t tilly_loader_domainlet_directory_at(const tilly_loader_t *loader,
                                                   size_t index);

/* Loads `path` (which must start with "domainlets.") from the configured
 * directories, adds it to the catalogue, and returns TILLY_OK.  A path that is
 * already present is TILLY_OK.  TILLY_NOT_FOUND means no directory contained
 * `<name>.lua`; a diagnostic records the searched directories. */
tilly_status_t tilly_loader_load_domainlet(tilly_loader_t *loader,
                                           tilly_string_t path);

size_t tilly_loader_module_count(const tilly_loader_t *loader);
const tilly_module_t *tilly_loader_module_at(const tilly_loader_t *loader, size_t index);
const tilly_module_t *tilly_loader_find_module(const tilly_loader_t *loader,
                                               tilly_string_t path);

size_t tilly_loader_symbol_pack_count(const tilly_loader_t *loader);
const tilly_module_t *tilly_loader_symbol_pack_at(const tilly_loader_t *loader, size_t index);

/* Preludes are the comma-separated defaults selected at build time, e.g.
 * "Proc,Env,Type,Expr,SExpr,booleans,string,integer".  The loader resolves
 * known names to their module paths and unknown names to symbol packs. */
tilly_status_t tilly_loader_set_preludes(tilly_loader_t *loader, tilly_string_t preludes);
tilly_string_t tilly_loader_preludes(const tilly_loader_t *loader);

/* Binds `alias` to `path` (the `G:Import` operation).  An empty alias binds
 * the module's final component.  Rebinding the same alias to the same path is
 * idempotent; any other duplicate is rejected. */
tilly_status_t tilly_loader_bind(tilly_loader_t *loader, tilly_string_t alias,
                                 tilly_string_t path);
tilly_status_t tilly_loader_bind_prelude_defaults(tilly_loader_t *loader);
tilly_string_t tilly_loader_resolve(const tilly_loader_t *loader, tilly_string_t alias);
size_t tilly_loader_alias_count(const tilly_loader_t *loader);
int tilly_loader_alias_at(const tilly_loader_t *loader, size_t index,
                          tilly_string_t *alias, tilly_string_t *path);
/* The complete Lua prelude the executor should evaluate.  It contains the
 * module table, the selected preludes, and (optionally) the manifest JSON.
 * The result is owned by the caller. */
tilly_status_t tilly_loader_render_lua(const tilly_loader_t *loader,
                                       tilly_string_t manifest_json,
                                       tilly_owned_string_t *out);

#ifdef __cplusplus
}
#endif

#endif /* TILLY_LOADER_H */
