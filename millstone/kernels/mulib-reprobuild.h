/* Compare reproducible build content digests.
 * See manual/mulib-reprobuild.md. C11, caller-owned buffers.
 */
#ifndef MULIB_REPROBUILD_H
#define MULIB_REPROBUILD_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_reprobuild(const unsigned char expected[32],const unsigned char actual[32]) {
return expected&&actual&&mulib_distro_digest_eq(expected,actual);
}
#ifdef __cplusplus
}
#endif
#endif
