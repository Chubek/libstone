/* Verify installed file digest set.
 * See manual/mulib-pkgverify.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGVERIFY_H
#define MULIB_PKGVERIFY_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgverify(const unsigned char expected[32],const unsigned char actual[32]) {
return expected&&actual&&mulib_distro_digest_eq(expected,actual);
}
#ifdef __cplusplus
}
#endif
#endif
