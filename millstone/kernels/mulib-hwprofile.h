/* Select hardware profile with exact architecture and required feature bits.
 * See manual/mulib-hwprofile.md. C11, caller-owned buffers.
 */
#ifndef MULIB_HWPROFILE_H
#define MULIB_HWPROFILE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_hwprofile(unsigned target,const unsigned *arch,const uint64_t *requires,size_t n,uint64_t available,size_t *out) {
if(!arch||!requires||!out)return 0;for(size_t i=0;i<n;i++)if(arch[i]==target&&!(requires[i]&~available)){*out=i;return 1;}return 0;
}
#ifdef __cplusplus
}
#endif
#endif
