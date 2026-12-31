/* Parse a native package dependency relation NAME [operator VERSION].
 * See manual/mulib-pkgrel.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGREL_H
#define MULIB_PKGREL_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgrel(const char *s,size_t n,mulib_distro_view *name,mulib_distro_view *op,mulib_distro_view *version) {
if(!s||!name||!op||!version||!n)return 0;size_t i=0;while(i<n&&(isalnum((unsigned char)s[i])||strchr("+.-_",s[i]))&&s[i])i++;
 if(!i)return 0;name->p=(const unsigned char*)s;name->n=i;while(i<n&&s[i]==' ')i++;size_t j=i;
 if(i<n&&strchr("<>=",s[i])&&s[i]){i++;if(i<n&&s[i]=='=')i++;}op->p=(const unsigned char*)s+j;op->n=i-j;while(i<n&&s[i]==' ')i++;
 version->p=(const unsigned char*)s+i;version->n=n-i;return (!!op->n)==(!!version->n);
}
#ifdef __cplusplus
}
#endif
#endif
