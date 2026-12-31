/* Validate an El Torito validation entry checksum and signature.
 * See manual/mulib-eltorito.md. C11, caller-owned buffers.
 */
#ifndef MULIB_ELTORITO_H
#define MULIB_ELTORITO_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_eltorito(const unsigned char *p,size_t n) {
if(!p||n<32||p[0]!=1||p[30]!=0x55||p[31]!=0xaa)return 0;uint32_t sum=0;for(size_t i=0;i<32;i+=2)sum+=(uint32_t)mulib_distro_le(p+i,2);return (sum&0xffff)==0;
}
#ifdef __cplusplus
}
#endif
#endif
