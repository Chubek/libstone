/* Format a target sysroot compiler argument without shell interpretation.
 * See manual/mulib-crossenv.md. C11, caller-owned buffers.
 */
#ifndef MULIB_CROSSENV_H
#define MULIB_CROSSENV_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_crossenv(const char *sysroot,char *out,size_t cap) {
if(!sysroot||!*sysroot||!out)return 0;const char p[]="--sysroot=";size_t n=strlen(sysroot);if(cap<sizeof p||n>cap-sizeof p)return 0;memcpy(out,p,sizeof p-1);memcpy(out+sizeof p-1,sysroot,n+1);return 1;
}
#ifdef __cplusplus
}
#endif
#endif
