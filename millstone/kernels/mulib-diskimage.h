/* Copy a partition payload into a bounded raw disk image buffer.
 * See manual/mulib-diskimage.md. C11, caller-owned buffers.
 */
#ifndef MULIB_DISKIMAGE_H
#define MULIB_DISKIMAGE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_diskimage(unsigned char *disk,size_t n,uint64_t offset,const unsigned char *payload,size_t len) {
if(!disk||!payload||!mulib_distro_range(offset,len,n))return 0;memcpy(disk+(size_t)offset,payload,len);return 1;
}
#ifdef __cplusplus
}
#endif
#endif
