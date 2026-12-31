/* Recognize ext-family superblock and construct an explicit external image backend argument vector.
 * See manual/mulib-ext2.md. C11, caller-owned buffers.
 */
#ifndef MULIB_EXT2_H
#define MULIB_EXT2_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_ext2(const unsigned char *p,size_t n) {
return p&&n>=1082&&!memcmp(p+1080,"\x53\xef",2);
}
#ifdef __cplusplus
}
#endif
#endif
