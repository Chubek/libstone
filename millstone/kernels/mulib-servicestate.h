/* Service lifecycle monotonic state transition with explicit failure.
 * See manual/mulib-servicestate.md. C11, caller-owned buffers.
 */
#ifndef MULIB_SERVICESTATE_H
#define MULIB_SERVICESTATE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_servicestate(unsigned *state,unsigned expected,unsigned next) {
if(!state||*state!=expected||expected>=4||next!=expected+1)return 0;*state=next;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
