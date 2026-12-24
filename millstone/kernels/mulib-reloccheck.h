
/** @file mulib-reloccheck.h
 * @brief Signed and unsigned field range.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_RELOCCHECK_H
#define MULIB_RELOCCHECK_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_reloccheck_fit(uint64_t v,unsigned bits,int sign){if(!bits||bits>64)return 0;if(bits==64)return 1;uint64_t m=(UINT64_C(1)<<(bits-(sign?1:0)))-1;return v<=m||(sign&&v>=UINT64_MAX-m);}
#ifdef __cplusplus
}
#endif
#endif
