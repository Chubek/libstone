/* Order mount prerequisites using deterministic topological sorting.
 * See manual/mulib-mountgraph.md. C11, caller-owned buffers.
 */
#ifndef MULIB_MOUNTGRAPH_H
#define MULIB_MOUNTGRAPH_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_mountgraph(size_t n,const mulib_distro_edge *e,size_t m,size_t *order,size_t *scratch) {
return mulib_distro_topo(n,e,m,order,scratch);
}
#ifdef __cplusplus
}
#endif
#endif
