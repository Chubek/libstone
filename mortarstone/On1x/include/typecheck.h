#ifndef SYSML_TYPECHECK_H
#define SYSML_TYPECHECK_H
#include "types.h"

/* Standalone library entry point; the CLI does not call this yet.
 * Pass a successfully parsed AST and an initially empty errors list.
 * Types and expression annotations belong to arena, which must outlive any
 * consumer of Expr.type. On failure annotations are partial and unusable.
 * warnings is optional and distinct from errors: missing match alternatives
 * are warnings, not type errors. Extern signatures establish static names;
 * this API does not supply foreign-function linkage or check a main ABI.
 * Stops at the first type error. Safe to call again with a fresh errors list.
 */
bool typecheck_program(Program *program, Arena *arena,
                       Diagnostics *errors, Diagnostics *warnings);
#endif
