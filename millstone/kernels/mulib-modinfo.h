/* Find a key=value member of a bounded ELF .modinfo section.
 * See manual/mulib-modinfo.md. C11, caller-owned buffers.
 */
#ifndef MULIB_MODINFO_H
#define MULIB_MODINFO_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_modinfo(const unsigned char *p,size_t n,const char *key,size_t ordinal,mulib_distro_view *out) {
if(!p||!key||!out)return 0;size_t k=strlen(key);for(size_t i=0;i<n;){const unsigned char *end=(const unsigned char*)memchr(p+i,0,n-i);if(!end)return 0;size_t z=(size_t)(end-p-i);if(z>k&&!memcmp(p+i,key,k)&&p[i+k]=='='){if(!ordinal){out->p=p+i+k+1;out->n=z-k-1;return 1;}ordinal--;}i+=z+1;}return 0;
}
#ifdef __cplusplus
}
#endif
#endif
