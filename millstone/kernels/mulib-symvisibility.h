
/** @file mulib-symvisibility.h
 * @brief ELF visibility propagation.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_SYMVISIBILITY_H
#define MULIB_SYMVISIBILITY_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline unsigned mulib_symvisibility_merge(unsigned a,unsigned b){static const unsigned rank[]={0,3,2,1};if(a>3||b>3)return UINT_MAX;return rank[a]>=rank[b]?a:b;}
#ifdef __cplusplus
}
#endif
#endif
