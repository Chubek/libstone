
/** @file mulib-relro.h
 * @brief Compute full-page protectable interior of a relocated range.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_RELRO_H
#define MULIB_RELRO_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-binalign.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_relro_range(uint64_t lo,uint64_t hi,uint64_t page,uint64_t *start,uint64_t *end){if(!start||!end||lo>hi||!mulib_binalign_up(lo,page,start))return 0;*end=hi&~(page-1);if(*end<*start)*end=*start;return 1;}
#ifdef __cplusplus
}
#endif
#endif
