/* Choose a library path for a requested SONAME from compatible candidates.
 * See manual/mulib-ldconfig.md. C11, caller-owned buffers.
 */
#ifndef MULIB_LDCONFIG_H
#define MULIB_LDCONFIG_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_ldconfig(const char *soname,const char *const *names,const char *const *paths,const uint8_t *compatible,size_t n,size_t *out) {
if(!soname||!names||!paths||!compatible||!out)return 0;size_t k=n;for(size_t i=0;i<n;i++)if(compatible[i]&&!strcmp(names[i],soname)&&(k==n||strcmp(paths[i],paths[k])<0))k=i;if(k==n)return 0;*out=k;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
