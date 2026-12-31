/* Check a filesystem recipe for executable regular init and valid ancestry.
 * See manual/mulib-initramfs-spec.md. C11, caller-owned buffers.
 */
#ifndef MULIB_INITRAMFS_SPEC_H
#define MULIB_INITRAMFS_SPEC_H
#include "detail/mulib-distro-core.h"
#include "mulib-fstree.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_initramfs_spec(const mulib_fstree_node *nodes,size_t n) {
if(!mulib_fstree_valid(nodes,n))return 0;size_t i=mulib_fstree_find(nodes,n,"init");return i<n&&(nodes[i].mode&0170000)==0100000&&(nodes[i].mode&0111)&&nodes[i].size;
}
#ifdef __cplusplus
}
#endif
#endif
