/* Compute recursive runtime dependency closure.
 * See manual/mulib-elfclosure.md. C11, caller-owned buffers.
 */
#ifndef MULIB_ELFCLOSURE_H
#define MULIB_ELFCLOSURE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_elfclosure(size_t n,const mulib_distro_edge *e,size_t m,const size_t *roots,size_t nr,uint8_t *marked) {
if(!e||!roots||!marked)return 0;for(size_t i=0;i<m;i++)if(e[i].from>=n||e[i].to>=n)return 0;memset(marked,0,n);for(size_t i=0;i<nr;i++){if(roots[i]>=n)return 0;marked[roots[i]]=1;}int change;do{change=0;for(size_t i=0;i<m;i++)if(marked[e[i].from]&&!marked[e[i].to]){marked[e[i].to]=1;change=1;}}while(change);return 1;
}
#ifdef __cplusplus
}
#endif
#endif
