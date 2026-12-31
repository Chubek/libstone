/* Scan fixed-size blocks and mark all-zero blocks for sparse writes.
 * See manual/mulib-sparseimage.md. C11, caller-owned buffers.
 */
#ifndef MULIB_SPARSEIMAGE_H
#define MULIB_SPARSEIMAGE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_sparseimage(const unsigned char *p,size_t n,size_t block,uint8_t *map,size_t cap,size_t *used) {
if(!p||!block||!map||!used)return 0;size_t count=n/block+(n%block!=0);if(count>cap)return 0;for(size_t i=0;i<count;i++){size_t off=i*block,z=n-off<block?n-off:block;unsigned v=0;for(size_t j=0;j<z;j++)v|=p[off+j];map[i]=(uint8_t)(v!=0);}*used=count;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
