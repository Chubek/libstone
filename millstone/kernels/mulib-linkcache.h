
/** @file mulib-linkcache.h
 * @brief Byte-exact cached input comparison (digest is prefilter only).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKCACHE_H
#define MULIB_LINKCACHE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-binview.h"
#include "mulib-linkdigest.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linkcache_equal(mulib_binview a,mulib_binview b,uint64_t digest){return a.n==b.n&&(!a.n||(a.p&&b.p&&mulib_linkdigest_digest(b.p,b.n)==digest&&!memcmp(a.p,b.p,a.n)));}
#ifdef __cplusplus
}
#endif
#endif
