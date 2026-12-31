/* Merge non-conflicting tree layers while retaining base order.
 * See manual/mulib-fsmerge.md. C11, caller-owned buffers.
 */
#ifndef MULIB_FSMERGE_H
#define MULIB_FSMERGE_H
#include "detail/mulib-distro-core.h"
#include "mulib-fstree.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_fsmerge(const mulib_fstree_node *a,size_t na,const mulib_fstree_node *b,size_t nb,mulib_fstree_node *out,size_t cap,size_t *used) {
if(!out||!used||na>cap||!mulib_fstree_valid(a,na)||!mulib_fstree_valid(b,nb))return 0;
 for(size_t i=0;i<na;i++)out[i]=a[i];size_t n=na;
 for(size_t i=0;i<nb;i++){size_t j=mulib_fstree_find(out,n,b[i].path);if(j<n){if((out[j].mode&0170000)!=0040000||(b[i].mode&0170000)!=0040000)return 0;}else{if(n==cap)return 0;out[n++]=b[i];}}
 if(!mulib_fstree_valid(out,n))return 0;*used=n;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
