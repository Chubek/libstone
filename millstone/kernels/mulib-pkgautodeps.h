/* Map required SONAME strings to unique package providers.
 * See manual/mulib-pkgautodeps.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGAUTODEPS_H
#define MULIB_PKGAUTODEPS_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgautodeps(const char *const *needs,size_t n,const char *const *sonames,const uint64_t *owner,size_t m,uint64_t *out,size_t *used) {
if(!needs||!sonames||!owner||!out||!used)return 0;size_t k=0;for(size_t i=0;i<n;i++){uint64_t id=0;for(size_t j=0;j<m;j++)if(!strcmp(needs[i],sonames[j])){if(!owner[j]||(id&&id!=owner[j]))return 0;id=owner[j];}if(!id)return 0;size_t j=0;while(j<k&&out[j]!=id)j++;if(j==k)out[k++]=id;}*used=k;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
