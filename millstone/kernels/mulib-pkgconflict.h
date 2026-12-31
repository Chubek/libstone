/* Find first exclusion edge violated by a candidate selection.
 * See manual/mulib-pkgconflict.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGCONFLICT_H
#define MULIB_PKGCONFLICT_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgconflict(const mulib_distro_edge *e,size_t m,const uint8_t *selected,size_t n,size_t *bad) {
if(!e||!selected||!bad)return 0;*bad=m;for(size_t i=0;i<m;i++){if(e[i].from>=n||e[i].to>=n)return 0;if(selected[e[i].from]&&selected[e[i].to]){*bad=i;return 2;}}return 1;
}
#ifdef __cplusplus
}
#endif
#endif
