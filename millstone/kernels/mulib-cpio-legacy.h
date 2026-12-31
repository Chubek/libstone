/* Parse an odc CPIO header's file and filename lengths.
 * See manual/mulib-cpio-legacy.md. C11, caller-owned buffers.
 */
#ifndef MULIB_CPIO_LEGACY_H
#define MULIB_CPIO_LEGACY_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_cpio_legacy(const char *h,size_t n,uint64_t *namesize,uint64_t *filesize) {
if(!h||n<76||memcmp(h,"070707",6)||!namesize||!filesize)return 0;
 uint64_t a,b;if(!mulib_distro_u64(h+59,6,8,&a)||!mulib_distro_u64(h+65,11,8,&b)||!a)return 0;*namesize=a;*filesize=b;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
