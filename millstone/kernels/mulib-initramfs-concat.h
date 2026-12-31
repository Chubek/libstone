/* Concatenate prevalidated archive members with four-byte zero alignment.
 * See manual/mulib-initramfs-concat.md. C11, caller-owned buffers.
 */
#ifndef MULIB_INITRAMFS_CONCAT_H
#define MULIB_INITRAMFS_CONCAT_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_initramfs_concat(mulib_distro_sink sink,void *ctx,const mulib_distro_view *members,size_t n) {
if(!sink||!members)return 0;const unsigned char zero[4]={0};size_t rem=0;for(size_t i=0;i<n;i++){if(!members[i].p||!members[i].n)return 0;if(rem&&!sink(ctx,zero,4-rem))return 0;if(!sink(ctx,members[i].p,members[i].n))return 0;rem=members[i].n%4;}return 1;
}
#ifdef __cplusplus
}
#endif
#endif
