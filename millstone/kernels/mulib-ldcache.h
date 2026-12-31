/* Recognize glibc legacy and new cache headers.
 * See manual/mulib-ldcache.md. C11, caller-owned buffers.
 */
#ifndef MULIB_LDCACHE_H
#define MULIB_LDCACHE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_ldcache(const unsigned char *p,size_t n) {
if(!p)return 0;if(n>=17&&!memcmp(p,"glibc-ld.so.cache",17))return 2;if(n>=11&&!memcmp(p,"ld.so-1.7.0",11))return 1;return 0;
}
#ifdef __cplusplus
}
#endif
#endif
