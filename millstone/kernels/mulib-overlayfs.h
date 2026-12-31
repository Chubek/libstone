/* Construct bounded lowerdir/upperdir/workdir mount options.
 * See manual/mulib-overlayfs.md. C11, caller-owned buffers.
 */
#ifndef MULIB_OVERLAYFS_H
#define MULIB_OVERLAYFS_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_overlayfs(const char *lower,const char *upper,const char *work,char *out,size_t cap) {
if(!lower||!upper||!work||!out||!cap||!strcmp(upper,work)||strpbrk(lower,",\\")||strpbrk(upper,",:\\")||strpbrk(work,",:\\"))return 0;
 if(lower[0]!='/'||upper[0]!='/'||work[0]!='/')return 0;int n=snprintf(out,cap,"lowerdir=%s,upperdir=%s,workdir=%s",lower,upper,work);return n>=0&&(size_t)n<cap;
}
#ifdef __cplusplus
}
#endif
#endif
