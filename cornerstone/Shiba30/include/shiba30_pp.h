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

#ifdef __cplusplus
}
#endif
#endif
