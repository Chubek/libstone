/* Order declared kernel build targets using deterministic topological sorting.
 * See manual/mulib-kbuild.md. C11, caller-owned buffers.
 */
#ifndef MULIB_KBUILD_H
#define MULIB_KBUILD_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_kbuild(size_t n,const mulib_distro_edge *e,size_t m,size_t *order,size_t *scratch) {
return mulib_distro_topo(n,e,m,order,scratch);
}
#ifdef __cplusplus
}
#endif
#endif
