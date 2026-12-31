/* Determine deterministic parent-before-child archive path ordering.
 * See manual/mulib-cpio-fs.md. C11, caller-owned buffers.
 */
#ifndef MULIB_CPIO_FS_H
#define MULIB_CPIO_FS_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_cpio_fs(const char *const *paths,size_t n,size_t *order) {
if(!paths||!order)return 0;
 for(size_t i=0;i<n;i++){if(!mulib_distro_relpath(paths[i]))return 0;order[i]=i;}
 for(size_t i=1;i<n;i++){size_t t=order[i],j=i;while(j&&strcmp(paths[t],paths[order[j-1]])<0){order[j]=order[j-1];j--;}order[j]=t;}
 for(size_t i=1;i<n;i++)if(!strcmp(paths[order[i-1]],paths[order[i]]))return 0;
 return 1;
}
#ifdef __cplusplus
}
#endif
#endif
