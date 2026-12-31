/* Find exclusive file ownership and report conflicting owners.
 * See manual/mulib-pkgownership.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGOWNERSHIP_H
#define MULIB_PKGOWNERSHIP_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgownership(const char *const *paths,const uint64_t *owners,size_t n,const char *path,uint64_t *owner) {
if(!paths||!owners||!path||!owner)return 0;uint64_t x=0;for(size_t i=0;i<n;i++)if(!strcmp(paths[i],path)){if(!owners[i]||(x&&x!=owners[i]))return 2;x=owners[i];}if(!x)return 0;*owner=x;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
