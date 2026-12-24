
/** @file mulib-peimports.h
 * @brief Decode PE32 or PE32+ ordinal thunk.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_PEIMPORTS_H
#define MULIB_PEIMPORTS_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_peimports_ordinal(uint64_t thunk,unsigned bits,uint16_t *id){if(!id||(bits!=32&&bits!=64)||(bits==32&&thunk>UINT32_MAX))return 0;uint64_t flag=UINT64_C(1)<<(bits-1);if(!(thunk&flag)||(thunk&~(flag|65535)))return 0;*id=(uint16_t)thunk;return 1;}
#ifdef __cplusplus
}
#endif
#endif
