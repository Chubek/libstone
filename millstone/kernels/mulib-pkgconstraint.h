/* Evaluate a package version against optional inclusive/exclusive interval.
 * See manual/mulib-pkgconstraint.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGCONSTRAINT_H
#define MULIB_PKGCONSTRAINT_H
#include "detail/mulib-distro-core.h"
#include "mulib-pkgversion.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgconstraint(const char *v,const char *lower,const char *upper,int include_lower,int include_upper) {
if(!v)return 0;int l=lower?mulib_pkgversion_compare(0,v,0,lower):1,u=upper?mulib_pkgversion_compare(0,v,0,upper):-1;return (l>0||(l==0&&include_lower))&&(u<0||(u==0&&include_upper));
}
#ifdef __cplusplus
}
#endif
#endif
