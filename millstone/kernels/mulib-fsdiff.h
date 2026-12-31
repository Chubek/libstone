/* Find added or changed file paths/content and deleted paths.
 * See manual/mulib-fsdiff.md. C11, caller-owned buffers.
 */
#ifndef MULIB_FSDIFF_H
#define MULIB_FSDIFF_H
#include "detail/mulib-distro-core.h"
#include "mulib-fstree.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_fsdiff(const mulib_fstree_node *a,size_t na,const mulib_fstree_node *b,size_t nb,uint8_t *changed,uint8_t *deleted) {
if(!a||!b||!changed||!deleted||!mulib_fstree_valid(a,na)||!mulib_fstree_valid(b,nb))return 0;
 for(size_t i=0;i<nb;i++){size_t j=mulib_fstree_find(a,na,b[i].path);changed[i]=(uint8_t)(j==na||a[j].mode!=b[i].mode||a[j].size!=b[i].size||a[j].uid!=b[i].uid||a[j].gid!=b[i].gid||!mulib_distro_digest_eq(a[j].digest,b[i].digest)|| (!!a[j].target!=!!b[i].target)||(a[j].target&&strcmp(a[j].target,b[i].target)));}
 for(size_t j=0;j<na;j++)deleted[j]=(uint8_t)(mulib_fstree_find(b,nb,a[j].path)==nb);return 1;
}
#ifdef __cplusplus
}
#endif
#endif
