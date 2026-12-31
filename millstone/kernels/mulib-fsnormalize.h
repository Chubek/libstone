/* Normalize tree metadata to a supplied reproducible owner and epoch.
 * See manual/mulib-fsnormalize.md. C11, caller-owned buffers.
 */
#ifndef MULIB_FSNORMALIZE_H
#define MULIB_FSNORMALIZE_H
#include "detail/mulib-distro-core.h"
#include "mulib-fstree.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_fsnormalize(mulib_fstree_node *nodes,size_t n,uint32_t uid,uint32_t gid,uint64_t epoch) {
if(!mulib_fstree_valid(nodes,n))return 0;
 for(size_t i=0;i<n;i++){nodes[i].uid=uid;nodes[i].gid=gid;nodes[i].mtime=epoch;}return 1;
}
#ifdef __cplusplus
}
#endif
#endif
