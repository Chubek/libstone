/* Enumerate candidates providing a requested virtual capability.
 * See manual/mulib-pkgprovides.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGPROVIDES_H
#define MULIB_PKGPROVIDES_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgprovides(const char *capability,const char *const *provides,const size_t *owners,size_t n,size_t *out,size_t cap,size_t *used) {
if(!capability||!provides||!owners||!out||!used)return 0;size_t k=0;for(size_t i=0;i<n;i++)if(provides[i]&&!strcmp(capability,provides[i])){if(k==cap)return 0;out[k++]=owners[i];}*used=k;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
