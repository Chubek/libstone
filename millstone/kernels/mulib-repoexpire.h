/* Validate observed repository freshness.
 * See manual/mulib-repoexpire.md. C11, caller-owned buffers.
 */
#ifndef MULIB_REPOEXPIRE_H
#define MULIB_REPOEXPIRE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_repoexpire(uint64_t version,uint64_t minimum,uint64_t expires,uint64_t now) {
return version>=minimum&&version!=0&&now<expires;
}
#ifdef __cplusplus
}
#endif
#endif
