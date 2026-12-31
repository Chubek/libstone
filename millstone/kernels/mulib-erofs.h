/* Probe erofs filesystem magic at a fixed superblock offset.
 * See manual/mulib-erofs.md. C11, caller-owned buffers.
 */
#ifndef MULIB_EROFS_H
#define MULIB_EROFS_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_erofs(const unsigned char *p,size_t n) {
return p&&n>=1028&&!memcmp(p+1024,"\xe2\xe1\xf5\xe0",4);
}
#ifdef __cplusplus
}
#endif
#endif
