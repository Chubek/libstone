/* Locate first selected package with an unsatisfied alternative group.
 * See manual/mulib-pkgexplain.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGEXPLAIN_H
#define MULIB_PKGEXPLAIN_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgexplain(const size_t *owner,const size_t *offset,const size_t *providers,size_t groups,size_t provider_count,const uint8_t *selected,size_t n,size_t *bad) {
if(!owner||!offset||!providers||!selected||!bad)return 0;for(size_t i=0;i<groups;i++){if(owner[i]>=n||offset[i]>offset[i+1]||offset[i+1]>provider_count)return 0;if(!selected[owner[i]])continue;int ok=0;for(size_t j=offset[i];j<offset[i+1];j++){if(providers[j]>=n)return 0;ok|=selected[providers[j]]!=0;}if(!ok){*bad=i;return 2;}}*bad=groups;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
