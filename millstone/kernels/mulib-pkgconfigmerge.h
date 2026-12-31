/* Resolve a three-way whole-file merge by comparing content digests.
 * See manual/mulib-pkgconfigmerge.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGCONFIGMERGE_H
#define MULIB_PKGCONFIGMERGE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgconfigmerge(const unsigned char base[32],const unsigned char local[32],const unsigned char incoming[32]) {
if(!base||!local||!incoming)return 0;if(mulib_distro_digest_eq(local,incoming)||mulib_distro_digest_eq(local,base))return 1;if(mulib_distro_digest_eq(incoming,base))return 2;return 3;
}
#ifdef __cplusplus
}
#endif
#endif
