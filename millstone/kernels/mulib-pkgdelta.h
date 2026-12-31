/* Apply bounded copy/literal delta operations.
 * See manual/mulib-pkgdelta.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGDELTA_H
#define MULIB_PKGDELTA_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {size_t off,len;int literal;} mulib_pkgdelta_op;
static inline int mulib_pkgdelta(const unsigned char *base,size_t base_n,const unsigned char *literal,size_t literal_n,const mulib_pkgdelta_op *ops,size_t n,unsigned char *out,size_t cap,size_t *used) {
if(!base||!literal||!ops||!out||!used)return 0;size_t k=0;for(size_t i=0;i<n;i++){size_t len=ops[i].len,off=ops[i].off,avail=ops[i].literal?literal_n:base_n;if(off>avail||len>avail-off||len>cap-k)return 0;memcpy(out+k,(ops[i].literal?literal:base)+off,len);k+=len;}*used=k;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
