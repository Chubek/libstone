/* Apply a context-checked contiguous replacement hunk.
 * See manual/mulib-patchapply.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PATCHAPPLY_H
#define MULIB_PATCHAPPLY_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_patchapply(const unsigned char *src,size_t n,size_t off,const unsigned char *removed,size_t nr,const unsigned char *added,size_t na,unsigned char *out,size_t cap,size_t *used) {
if(!src||!removed||!added||!out||!used||off>n||nr>n-off||memcmp(src+off,removed,nr)||n-nr>cap||na>cap-(n-nr))return 0;memcpy(out,src,off);memcpy(out+off,added,na);memcpy(out+off+na,src+off+nr,n-off-nr);*used=n-nr+na;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
