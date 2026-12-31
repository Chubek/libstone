/* Read a SUSP extension entry header and payload.
 * See manual/mulib-rockridge.md. C11, caller-owned buffers.
 */
#ifndef MULIB_ROCKRIDGE_H
#define MULIB_ROCKRIDGE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_rockridge(const unsigned char *p,size_t n,char sig[3],mulib_distro_view *payload) {
if(!p||n<4||!sig||!payload||p[2]<4||p[2]>n||p[3]!=1)return 0;sig[0]=(char)p[0];sig[1]=(char)p[1];sig[2]=0;payload->p=p+4;payload->n=p[2]-4;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
