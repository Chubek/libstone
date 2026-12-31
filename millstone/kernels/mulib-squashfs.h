/* Probe squashfs filesystem magic at a fixed superblock offset.
 * See manual/mulib-squashfs.md. C11, caller-owned buffers.
 */
#ifndef MULIB_SQUASHFS_H
#define MULIB_SQUASHFS_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_squashfs(const unsigned char *p,size_t n) {
return p&&n>=4&&!memcmp(p+0,"hsqs",4);
}
#ifdef __cplusplus
}
#endif
#endif
