/* Find key=value data in a bounded NUL-separated kernel uevent message.
 * See manual/mulib-uevent.md. C11, caller-owned buffers.
 */
#ifndef MULIB_UEVENT_H
#define MULIB_UEVENT_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_uevent(const unsigned char *p,size_t n,const char *key,mulib_distro_view *out) {
if(!p||!key||!out)return 0;size_t k=strlen(key),i=0;while(i<n){const unsigned char *end=(const unsigned char*)memchr(p+i,0,n-i);if(!end)return 0;size_t z=(size_t)(end-p-i);if(z>k&&!memcmp(p+i,key,k)&&p[i+k]=='='){out->p=p+i+k+1;out->n=z-k-1;return 1;}i+=z+1;}return 0;
}
#ifdef __cplusplus
}
#endif
#endif
