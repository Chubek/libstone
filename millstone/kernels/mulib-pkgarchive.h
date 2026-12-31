/* Bounded native SPKG section directory reader and writer.
 * See manual/mulib-pkgarchive.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGARCHIVE_H
#define MULIB_PKGARCHIVE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {mulib_distro_view metadata,manifest,payload;} mulib_pkgarchive_parts;
static inline int mulib_pkgarchive_open(const void *p,size_t n,mulib_pkgarchive_parts *out){
 if(!p||!out||n<32||memcmp(p,"SPKG001\0",8))return 0;
 const unsigned char *b=(const unsigned char*)p;size_t off=32;mulib_distro_view a[3];for(size_t i=0;i<3;i++){uint64_t z=mulib_distro_le(b+8+8*i,8);if(!mulib_distro_range(off,z,n))return 0;a[i].p=b+off;a[i].n=(size_t)z;off+=(size_t)z;}if(off!=n)return 0;out->metadata=a[0];out->manifest=a[1];out->payload=a[2];return 1;
}
static inline int mulib_pkgarchive_write(mulib_distro_sink sink,void *ctx,mulib_pkgarchive_parts a){if(!sink)return 0;
 unsigned char h[32]={0};memcpy(h,"SPKG001",7);mulib_distro_view v[]={a.metadata,a.manifest,a.payload};for(size_t i=0;i<3;i++){if(v[i].n&&!v[i].p)return 0;mulib_distro_putle(h+8+i*8,v[i].n,8);}if(!sink(ctx,h,32))return 0;for(size_t i=0;i<3;i++)if(v[i].n&&!sink(ctx,v[i].p,v[i].n))return 0;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
