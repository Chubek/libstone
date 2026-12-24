
/** @file mulib-branchrange.h
 * @brief Check signed scaled branch displacement.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_BRANCHRANGE_H
#define MULIB_BRANCHRANGE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-reloccheck.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_branchrange_fits(uint64_t from,uint64_t to,unsigned bits,unsigned shift){if(!bits||bits>64||shift>=64)return 0;uint64_t d=to-from;if(shift){if(d&((UINT64_C(1)<<shift)-1))return 0;uint64_t x=d>>shift;if(d>>63)x|=UINT64_MAX<<(64-shift);d=x;}return mulib_reloccheck_fit(d,bits,1);}
#ifdef __cplusplus
}
#endif
#endif
