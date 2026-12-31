/* Recognize QCOW2 image header and construct an explicit external image backend argument vector.
 * See manual/mulib-qcow2.md. C11, caller-owned buffers.
 */
#ifndef MULIB_QCOW2_H
#define MULIB_QCOW2_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_qcow2(const unsigned char *p,size_t n) {
return p&&n>=4&&!memcmp(p+0,"QFI\xfb",4);
}
#ifdef __cplusplus
}
#endif
#endif
