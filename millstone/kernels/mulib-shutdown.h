/* Reverse a validated startup order to produce shutdown order.
 * See manual/mulib-shutdown.md. C11, caller-owned buffers.
 */
#ifndef MULIB_SHUTDOWN_H
#define MULIB_SHUTDOWN_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_shutdown(const size_t *startup,size_t n,size_t *out) {
if(!startup||!out)return 0;for(size_t i=0;i<n;i++){if(startup[i]>=n)return 0;for(size_t j=0;j<i;j++)if(startup[j]==startup[i])return 0;}for(size_t i=0;i<n;i++)out[i]=startup[n-i-1];return 1;
}
#ifdef __cplusplus
}
#endif
#endif
