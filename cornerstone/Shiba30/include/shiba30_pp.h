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

#ifdef __cplusplus
}
#endif
#endif
