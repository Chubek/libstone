/* Deduplicate and order deferred trigger IDs.
 * See manual/mulib-pkgtrigger.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGTRIGGER_H
#define MULIB_PKGTRIGGER_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgtrigger(uint64_t *ids,size_t n,size_t *used) {
if(!ids||!used)return 0;for(size_t i=1;i<n;i++){uint64_t v=ids[i];size_t j=i;while(j&&ids[j-1]>v){ids[j]=ids[j-1];j--;}ids[j]=v;}size_t k=0;for(size_t i=0;i<n;i++)if(!k||ids[i]!=ids[k-1])ids[k++]=ids[i];*used=k;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
