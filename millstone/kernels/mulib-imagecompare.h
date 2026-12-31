/* Locate first differing byte or length mismatch between images.
 * See manual/mulib-imagecompare.md. C11, caller-owned buffers.
 */
#ifndef MULIB_IMAGECOMPARE_H
#define MULIB_IMAGECOMPARE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_imagecompare(const unsigned char *a,size_t na,const unsigned char *b,size_t nb,size_t *first) {
if(!a||!b||!first)return 0;size_t n=na<nb?na:nb;for(size_t i=0;i<n;i++)if(a[i]!=b[i]){*first=i;return 2;}*first=n;return na==nb?1:2;
}
#ifdef __cplusplus
}
#endif
#endif
