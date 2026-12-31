/* Serialize ordered 32-byte input digests into a provenance sink.
 * See manual/mulib-buildprovenance.md. C11, caller-owned buffers.
 */
#ifndef MULIB_BUILDPROVENANCE_H
#define MULIB_BUILDPROVENANCE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_buildprovenance(mulib_distro_sink sink,void *ctx,const unsigned char *digests,size_t n) {
if(!sink||!digests||n>SIZE_MAX/32)return 0;unsigned char h[8];mulib_distro_putle(h,n,8);return sink(ctx,h,8)&&(!n||sink(ctx,digests,n*32));
}
#ifdef __cplusplus
}
#endif
#endif
