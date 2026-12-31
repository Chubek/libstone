/* Check required root paths and directory structure in FSIR.
 * See manual/mulib-rootfscheck.md. C11, caller-owned buffers.
 */
#ifndef MULIB_ROOTFSCHECK_H
#define MULIB_ROOTFSCHECK_H
#include "detail/mulib-distro-core.h"
#include "mulib-fstree.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_rootfscheck(const mulib_fstree_node *nodes,size_t n,const char *const *required,size_t count) {
if(!required||!mulib_fstree_valid(nodes,n))return 0;for(size_t i=0;i<count;i++)if(mulib_fstree_find(nodes,n,required[i])==n)return 0;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
