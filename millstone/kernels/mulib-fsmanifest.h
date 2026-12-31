/* Validate FSIR tree and sum regular-file payload bytes.
 * See manual/mulib-fsmanifest.md. C11, caller-owned buffers.
 */
#ifndef MULIB_FSMANIFEST_H
#define MULIB_FSMANIFEST_H
#include "detail/mulib-distro-core.h"
#include "mulib-fstree.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_fsmanifest(const mulib_fstree_node *a,size_t n,uint64_t *total) {
if(!total||!mulib_fstree_valid(a,n))return 0;
 uint64_t z=0;for(size_t i=0;i<n;i++)if((a[i].mode&0170000)==0100000){if(a[i].size>UINT64_MAX-z)return 0;z+=a[i].size;}*total=z;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
