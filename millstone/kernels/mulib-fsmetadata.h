/* Check POSIX mode/type and size constraints.
 * See manual/mulib-fsmetadata.md. C11, caller-owned buffers.
 */
#ifndef MULIB_FSMETADATA_H
#define MULIB_FSMETADATA_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_fsmetadata(uint32_t mode,uint64_t size,uint32_t links) {
unsigned t=mode&0170000;if(!links||(mode&~0177777u))return 0;
 return t==0100000||(t==0120000&&size>0)||((t==0040000||t==0020000||t==0060000||t==0010000)&&!size);
}
#ifdef __cplusplus
}
#endif
#endif
