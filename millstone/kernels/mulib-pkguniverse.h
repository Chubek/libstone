/* Select highest version compatible with a name and architecture.
 * See manual/mulib-pkguniverse.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGUNIVERSE_H
#define MULIB_PKGUNIVERSE_H
#include "detail/mulib-distro-core.h"
#include "mulib-pkgversion.h"
#include "mulib-pkgarch.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkguniverse(const char *name,const char *arch,const char *const *names,const char *const *versions,const char *const *arches,size_t n,size_t *out) {
if(!name||!arch||!names||!versions||!arches||!out)return 0;size_t k=n;
 for(size_t i=0;i<n;i++)if(names[i]&&versions[i]&&arches[i]&&!strcmp(name,names[i])&&mulib_pkgarch(arch,arches[i])&&(k==n||mulib_pkgversion_compare(0,versions[i],0,versions[k])>0))k=i;
 if(k==n)return 0;*out=k;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
