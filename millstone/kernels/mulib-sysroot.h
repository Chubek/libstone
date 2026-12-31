/* Map an absolute target path into a caller-selected sysroot.
 * See manual/mulib-sysroot.md. C11, caller-owned buffers.
 */
#ifndef MULIB_SYSROOT_H
#define MULIB_SYSROOT_H
#include "detail/mulib-distro-core.h"
#include "mulib-fspathsafe.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_sysroot(const char *root,const char *target,char *out,size_t cap) {
if(!target||*target!='/')return 0;return mulib_fspathsafe(root,target+1,out,cap);
}
#ifdef __cplusplus
}
#endif
#endif
