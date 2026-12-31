/* Probe ext4 filesystem magic at a fixed superblock offset.
 * See manual/mulib-ext4.md. C11, caller-owned buffers.
 */
#ifndef MULIB_EXT4_H
#define MULIB_EXT4_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_ext4(const unsigned char *p,size_t n) {
return p&&n>=1082&&!memcmp(p+1080,"\x53\xef",2);
}
#ifdef __cplusplus
}
#endif
#endif
