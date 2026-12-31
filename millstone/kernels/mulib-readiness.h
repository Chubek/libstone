/* Accept a ready signal only from the expected generation and before deadline.
 * See manual/mulib-readiness.md. C11, caller-owned buffers.
 */
#ifndef MULIB_READINESS_H
#define MULIB_READINESS_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_readiness(uint64_t expected,uint64_t observed,uint64_t now,uint64_t deadline,int ready) {
return expected&&expected==observed&&now<=deadline&&ready;
}
#ifdef __cplusplus
}
#endif
#endif
