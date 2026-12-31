/* Rollback operation monotonic state transition with explicit failure.
 * See manual/mulib-pkgrollback.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGROLLBACK_H
#define MULIB_PKGROLLBACK_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgrollback(unsigned *state,unsigned expected,unsigned next) {
if(!state||*state!=expected||expected>=3||next!=expected+1)return 0;*state=next;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
