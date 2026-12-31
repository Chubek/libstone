/* Match build cache fingerprint.
 * See manual/mulib-buildcache.md. C11, caller-owned buffers.
 */
#ifndef MULIB_BUILDCACHE_H
#define MULIB_BUILDCACHE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_buildcache(const unsigned char expected[32],const unsigned char actual[32]) {
return expected&&actual&&mulib_distro_digest_eq(expected,actual);
}
#ifdef __cplusplus
}
#endif
#endif
