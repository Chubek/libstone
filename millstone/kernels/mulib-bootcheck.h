/* Check Linux x86 boot protocol header signature and boot flag.
 * See manual/mulib-bootcheck.md. C11, caller-owned buffers.
 */
#ifndef MULIB_BOOTCHECK_H
#define MULIB_BOOTCHECK_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_bootcheck(const unsigned char *p,size_t n) {
return p&&n>=0x208&&p[0x1fe]==0x55&&p[0x1ff]==0xaa&&!memcmp(p+0x202,"HdrS",4)&&mulib_distro_le(p+0x206,2)>=0x200;
}
#ifdef __cplusplus
}
#endif
#endif
