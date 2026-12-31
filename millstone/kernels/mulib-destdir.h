/* Join a canonical target-relative path under a staging directory.
 * See manual/mulib-destdir.md. C11, caller-owned buffers.
 */
#ifndef MULIB_DESTDIR_H
#define MULIB_DESTDIR_H
#include "detail/mulib-distro-core.h"
#include "mulib-fspathsafe.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_destdir(const char *staging,const char *target,char *out,size_t cap) {
if(!target||target[0]!='/')return 0;return mulib_fspathsafe(staging,target+1,out,cap);
}
#ifdef __cplusplus
}
#endif
#endif
