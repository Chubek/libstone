
/** @file mulib-lazybind.h
 * @brief Resolve and populate caller-owned lazy binding slots (serialized caller).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LAZYBIND_H
#define MULIB_LAZYBIND_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_lazybind_resolve(uintptr_t *slot,const char *name,uintptr_t (*resolver)(void *,const char *),void *ctx){if(!slot||!name||!resolver)return 0;if(*slot)return 1;uintptr_t v=resolver(ctx,name);if(!v)return 0;*slot=v;return 1;}
#ifdef __cplusplus
}
#endif
#endif
