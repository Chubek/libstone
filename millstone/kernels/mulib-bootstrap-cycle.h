/* Identify whether selected bootstrap edges are acyclic after removing explicitly disabled edges.
 * See manual/mulib-bootstrap-cycle.md. C11, caller-owned buffers.
 */
#ifndef MULIB_BOOTSTRAP_CYCLE_H
#define MULIB_BOOTSTRAP_CYCLE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_bootstrap_cycle(size_t n,const mulib_distro_edge *e,const uint8_t *disabled,size_t m,mulib_distro_edge *scratch,size_t *order,size_t *degree) {
if(!e||!disabled||!scratch)return 0;size_t k=0;for(size_t i=0;i<m;i++)if(!disabled[i])scratch[k++]=e[i];return mulib_distro_topo(n,scratch,k,order,degree);
}
#ifdef __cplusplus
}
#endif
#endif
