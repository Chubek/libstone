
/** @file mulib-elfversion.h
 * @brief Decode version index and hidden flag.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_ELFVERSION_H
#define MULIB_ELFVERSION_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_elfversion_decode(uint16_t word,uint16_t *idx,int *hidden){if(!idx||!hidden)return 0;*idx=word&0x7fff;*hidden=(word>>15)&1;return 1;}
#ifdef __cplusplus
}
#endif
#endif
