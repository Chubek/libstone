/* Validate loop device image offset and length.
 * See manual/mulib-loopplan.md. C11, caller-owned buffers.
 */
#ifndef MULIB_LOOPPLAN_H
#define MULIB_LOOPPLAN_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_loopplan(uint64_t start,uint64_t length,uint64_t alignment,uint64_t limit,uint64_t *aligned) {
if(!aligned||!alignment||!length)return 0;uint64_t rem=start%alignment,add=rem?alignment-rem:0;if(start>limit||add>limit-start)return 0;start+=add;if(length>limit-start)return 0;*aligned=start;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
