/* Parse a property from a decompressed .PKGINFO text member.
 * See manual/mulib-pacman-package.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PACMAN_PACKAGE_H
#define MULIB_PACMAN_PACKAGE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pacman_package(const char *s,size_t n,const char *key,mulib_distro_view *out) {
if(!s||!key||!out)return 0;size_t k=strlen(key),i=0;
 while(i<n){size_t j=i;while(j<n&&s[j]!='\n')j++;if(j-i>k+3&&!memcmp(s+i,key,k)&&!memcmp(s+i+k," = ",3)){out->p=(const unsigned char*)s+i+k+3;out->n=j-i-k-3;return 1;}i=j+(j<n);}return 0;
}
#ifdef __cplusplus
}
#endif
#endif
