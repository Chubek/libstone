
/** @file mulib-linkdigest.h
 * @brief Deterministic FNV-1a 64-bit change fingerprint (not cryptographic).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKDIGEST_H
#define MULIB_LINKDIGEST_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline uint64_t mulib_linkdigest_digest(const unsigned char *p,size_t n){uint64_t h=UINT64_C(14695981039346656037);if(!p&&n)return 0;for(size_t i=0;i<n;i++)h=(h^p[i])*UINT64_C(1099511628211);return h;}
#ifdef __cplusplus
}
#endif
#endif
