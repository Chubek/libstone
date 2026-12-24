
/** @file mulib-ifunc.h
 * @brief Invoke explicitly supplied indirect function resolver.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_IFUNC_H
#define MULIB_IFUNC_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_ifunc_resolve(uintptr_t (*f)(void *),void *ctx,uintptr_t *target){if(!f||!target)return 0;uintptr_t t=f(ctx);if(!t)return 0;*target=t;return 1;}
#ifdef __cplusplus
}
#endif
#endif
