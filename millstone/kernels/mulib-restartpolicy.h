/* Compute capped exponential restart delay and enforce retry budget.
 * See manual/mulib-restartpolicy.md. C11, caller-owned buffers.
 */
#ifndef MULIB_RESTARTPOLICY_H
#define MULIB_RESTARTPOLICY_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_restartpolicy(uint64_t initial,uint64_t maximum,unsigned attempt,unsigned limit,uint64_t *delay) {
if(!delay||attempt>=limit||initial>maximum)return 0;uint64_t x=initial;while(attempt--&&x<maximum){if(x>maximum-x)x=maximum;else x*=2;}*delay=x;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
