/* Choose first unused UID/GID in a bounded numeric interval.
 * See manual/mulib-sysusers.md. C11, caller-owned buffers.
 */
#ifndef MULIB_SYSUSERS_H
#define MULIB_SYSUSERS_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_sysusers(const uint32_t *used,size_t n,uint32_t low,uint32_t high,uint32_t *out) {
if(!used||!out||low>high)return 0;uint32_t x=low;for(;;){size_t i=0;for(;i<n;i++)if(used[i]==x)break;if(i==n){*out=x;return 1;}if(x==high)return 0;x++;}
}
#ifdef __cplusplus
}
#endif
#endif
