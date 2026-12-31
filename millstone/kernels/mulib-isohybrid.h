/* Recognize an ISO with both MBR and ISO9660 signatures.
 * See manual/mulib-isohybrid.md. C11, caller-owned buffers.
 */
#ifndef MULIB_ISOHYBRID_H
#define MULIB_ISOHYBRID_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_isohybrid(const unsigned char *p,size_t n) {
return p&&n>=32774&&p[510]==0x55&&p[511]==0xaa&&!memcmp(p+32769,"CD001",5);
}
#ifdef __cplusplus
}
#endif
#endif
