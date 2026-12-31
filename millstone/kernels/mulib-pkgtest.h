/* Check a package lifecycle result sequence against expected statuses.
 * See manual/mulib-pkgtest.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGTEST_H
#define MULIB_PKGTEST_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgtest(const int *expected,const int *actual,size_t n,size_t *first) {
if(!expected||!actual||!first)return 0;for(size_t i=0;i<n;i++)if(expected[i]!=actual[i]){*first=i;return 2;}*first=n;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
