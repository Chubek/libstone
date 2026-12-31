/* Rank available mirrors by measured failure count and latency.
 * See manual/mulib-repomirror.md. C11, caller-owned buffers.
 */
#ifndef MULIB_REPOMIRROR_H
#define MULIB_REPOMIRROR_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_repomirror(const uint32_t *failures,const uint64_t *latency,const uint8_t *available,size_t n,size_t *out) {
if(!failures||!latency||!available||!out)return 0;size_t k=n;for(size_t i=0;i<n;i++)if(available[i]&&(k==n||failures[i]<failures[k]||(failures[i]==failures[k]&&latency[i]<latency[k])))k=i;if(k==n)return 0;*out=k;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
