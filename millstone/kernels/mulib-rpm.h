/* Validate RPM lead and first header framing.
 * See manual/mulib-rpm.md. C11, caller-owned buffers.
 */
#ifndef MULIB_RPM_H
#define MULIB_RPM_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_rpm(const unsigned char *p,size_t n,size_t *next) {
if(!p||!next||n<112||memcmp(p,"\xed\xab\xee\xdb",4)||memcmp(p+96,"\x8e\xad\xe8\x01",4))return 0;
 uint64_t count=mulib_distro_be(p+104,4),len=mulib_distro_be(p+108,4),end=112+16*count+len;if(end>n)return 0;*next=(size_t)end;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
