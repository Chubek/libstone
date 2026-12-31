/* Validate next resumable download range against declared object size.
 * See manual/mulib-repofetch.md. C11, caller-owned buffers.
 */
#ifndef MULIB_REPOFETCH_H
#define MULIB_REPOFETCH_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_repofetch(uint64_t total,uint64_t received,uint64_t max_chunk,uint64_t *start,uint64_t *length) {
if(!start||!length||received>total||!max_chunk)return 0;*start=received;*length=total-received<max_chunk?total-received:max_chunk;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
