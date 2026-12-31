/* Identify GNU long-name and long-link extension payloads.
 * See manual/mulib-gnutar.md. C11, caller-owned buffers.
 */
#ifndef MULIB_GNUTAR_H
#define MULIB_GNUTAR_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_gnutar(unsigned type,const void *p,size_t n,mulib_distro_view *out) {
if((type!='L'&&type!='K')||!p||!n||!out)return 0;
 const unsigned char *b=(const unsigned char*)p;const unsigned char *end=(const unsigned char*)memchr(b,0,n);if(!end||end==b)return 0;
 out->p=b;out->n=(size_t)(end-b);return 1;
}
#ifdef __cplusplus
}
#endif
#endif
