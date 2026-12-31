/* Validate declared build-phase prerequisites and output ownership.
 * See manual/mulib-buildrecipe.md. C11, caller-owned buffers.
 */
#ifndef MULIB_BUILDRECIPE_H
#define MULIB_BUILDRECIPE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_buildrecipe(const char *const *outputs,size_t n,const mulib_distro_edge *edges,size_t m,size_t *order,size_t *scratch) {
if(!outputs)return 0;for(size_t i=0;i<n;i++){if(!mulib_distro_relpath(outputs[i]))return 0;for(size_t j=0;j<i;j++)if(!strcmp(outputs[i],outputs[j]))return 0;}return mulib_distro_topo(n,edges,m,order,scratch);
}
#ifdef __cplusplus
}
#endif
#endif
