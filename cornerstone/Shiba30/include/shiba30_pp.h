#ifndef SHIBA30_PP_H
#define SHIBA30_PP_H

#include "shiba30.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Register a macro for subsequent preprocessing runs, or define it in the
 * current macro environment when called from a preprocessing hook. Replacement text may
 * be empty. Pass a comma-separated parameter list without parentheses for a
 * function-like macro (empty for zero parameters and ... for variadics). */
int sh_define_object(sh_context *, const char *name, const char *replacement);
int sh_define_function(sh_context *, const char *name, const char *parameters,
                       const char *replacement);

/* Active preprocessing only. Return 1 on success. A missing macro is a
 * successful query with *present == 0. Undefining a missing definition is
 * harmless. Built-in operators retain their normal preprocessor semantics.
 * Expand one line at a positive logical line number. The writer receives a
 * borrowed spelling (without a newline) once, including for empty output. */
int sh_pp_defined(sh_context *, const char *name, int *present);
int sh_pp_undef(sh_context *, const char *name);
int sh_pp_expand(sh_context *, const char *source, size_t line, sh_write, void *user);
/* Inspect or modify the current translation's macro environment. These
 * functions are available only while a preprocessing hook is running; they
 * do not change definitions registered for later translations.
 * sh_macro_defined returns its answer through result. sh_macro_undef succeeds
 * even when the name was not defined. sh_macro_expand writes the expanded
 * token spelling (not a NUL-terminated string) to the borrowed writer. Its
 * source must be a NUL-terminated single line without CR or LF. */
int sh_macro_defined(sh_context *, const char *name, int *result);
int sh_macro_undef(sh_context *, const char *name);
int sh_macro_expand(sh_context *, const char *source, sh_write, void *writer);

#ifdef __cplusplus
}
#endif
#endif
