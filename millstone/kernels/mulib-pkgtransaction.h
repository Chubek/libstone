/* Package transaction monotonic state transition with explicit failure.
 * See manual/mulib-pkgtransaction.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGTRANSACTION_H
#define MULIB_PKGTRANSACTION_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgtransaction(unsigned *state,unsigned expected,unsigned next) {
if(!state||*state!=expected||expected>=5||next!=expected+1)return 0;*state=next;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
