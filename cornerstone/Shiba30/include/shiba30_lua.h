#ifndef SHIBA30_LUA_H
#define SHIBA30_LUA_H
#include "shiba30.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Register a CCAMR Lua pass. Copies the NUL-terminated source for the lifetime
 * of the context. Returns one on success or zero with a diagnostic in sh_error.
 *
 * A fresh interpreter runs each invocation. Its local lshiba30 table provides
 * root(), count(), node(id), instruction_count(), instruction(id), edge_count(),
 * and edge(index). Lookup results are snapshots: nodes have kind, text, begin, end,
 * and children; instructions have op, text, and origin; edges have from, to,
 * and relation. IDs and half-open prepared-source byte offsets are zero-based.
 * Missing entries return nil. Node children form a dense one-based list of
 * AST IDs. An instruction's origin is an AST node ID or nil.
 *
 * Semantic queries: semantic_status(), semantic_revision(), semantic_type(id),
 * semantic_declaration(id), semantic_visible(id), diag_count(), diag(index).
 * Status/severity values use the C enums in shiba30_semantic.h/shiba30_diag.h.
 * Types and diagnostics are copied snapshots, invisible/unknown IDs return
 * nil (visible names return a list). Wide unsigned sizes above the Lua signed
 * integer range are decimal strings. Only SH_ANALYZE stage scripts can call
 * semantic_emit(id, code, message, warningBoolean); emitted diagnostics are
 * structured reports, and errors reject compilation independently of Lua pcall.
 *
 * Only SH_DESUGAR and SH_TRANSFORM may call rewrite(id, kind, text) or
 * replace(id, kind, text, ...children), which preserves the node span.
 * Only SH_ADAPT may call
 * clear_ir(), emit(op, text, origin), and connect(from, to, relation). emit
 * accepts nil for a missing origin and returns the instruction ID.
 * load_library(path) and call(handle, operation, bytes) use the native plugin
 * ABI in shiba30_plugin.h. Uncaught Lua errors fail compilation. Compilations
 * with no_scripts reject Lua passes when their phase is reached.
 */
int sh_lua_stage(sh_context *, sh_phase, const char *script);

#ifdef __cplusplus
}
#endif
#endif
