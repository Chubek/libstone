/* Validate a relative path strictly and join it lexically under a prefix.
 * See manual/mulib-fspathsafe.md. C11, caller-owned buffers.
 */
#ifndef MULIB_FSPATHSAFE_H
#define MULIB_FSPATHSAFE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_fspathsafe(const char *base,const char *path,char *out,size_t cap) {
if(!base||!out||!mulib_distro_relpath(path))return 0;
 size_t a=strlen(base),b=strlen(path);if(!a||a>=cap||b>=cap-a-1)return 0;
 memcpy(out,base,a);out[a]='/';memcpy(out+a+1,path,b+1);return 1;
}
#ifdef __cplusplus
}
#endif
#endif
