/* Read one length-prefixed POSIX PAX key/value record.
 * See manual/mulib-pax.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PAX_H
#define MULIB_PAX_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pax(const char *p,size_t n,size_t *used,mulib_distro_view *key,mulib_distro_view *value) {
if(!p||!used||!key||!value)return 0;
 size_t i=0;while(i<n&&p[i]>='0'&&p[i]<='9')i++;
 uint64_t z;if(i==n||p[i]!=' '||!mulib_distro_u64(p,i,10,&z)||z>n||z<=i+3||p[z-1]!='\n')return 0;
 size_t a=i+1,j=a;while(j<z-1&&p[j]!='=')j++;if(j==a||j==z-1)return 0;
 key->p=(const unsigned char*)p+a;key->n=j-a;value->p=(const unsigned char*)p+j+1;value->n=(size_t)z-j-2;*used=(size_t)z;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
