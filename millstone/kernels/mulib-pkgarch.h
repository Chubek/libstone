/* Check exact architecture or architecture-independent payload.
 * See manual/mulib-pkgarch.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGARCH_H
#define MULIB_PKGARCH_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgarch(const char *target,const char *candidate) {
return target&&candidate&&*target&&(!strcmp(target,candidate)||!strcmp(candidate,"noarch")||!strcmp(candidate,"all"));
}
#ifdef __cplusplus
}
#endif
#endif
