/* Translate a dependency with alternative providers into one CNF clause.
 * See manual/mulib-pkgcnf.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGCNF_H
#define MULIB_PKGCNF_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgcnf(size_t owner,const size_t *providers,size_t n,int *out,size_t cap,size_t *used) {
if(owner>=INT_MAX||(!providers&&n)||!out||!used||n>=cap)return 0;
 for(size_t i=0;i<n;i++)if(providers[i]>=INT_MAX)return 0;out[0]=-(int)(owner+1);for(size_t i=0;i<n;i++)out[i+1]=(int)(providers[i]+1);*used=n+1;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
