/* Validate native package identifiers and required metadata.
 * See manual/mulib-pkgmeta.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGMETA_H
#define MULIB_PKGMETA_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgmeta(const char *name,const char *version,const char *arch) {
if(!name||!*name||!version||!*version||!arch||!*arch)return 0;
 for(const char *p=name;*p;p++)if(!isalnum((unsigned char)*p)&&!strchr("+-._",*p))return 0;
 if(name[0]=='.'||strchr(version,'/')||strchr(arch,'/'))return 0;
 return 1;
}
#ifdef __cplusplus
}
#endif
#endif
