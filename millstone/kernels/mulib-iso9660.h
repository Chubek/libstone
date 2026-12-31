/* Recognize ISO9660 primary volume descriptor and construct an explicit external image backend argument vector.
 * See manual/mulib-iso9660.md. C11, caller-owned buffers.
 */
#ifndef MULIB_ISO9660_H
#define MULIB_ISO9660_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_iso9660(const unsigned char *p,size_t n) {
return p&&n>=32774&&!memcmp(p+32769,"CD001",5);
}
#ifdef __cplusplus
}
#endif
#endif
