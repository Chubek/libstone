
/** @file mulib-elfcompress.h
 * @brief Read ELF compressed-section headers (payload decompression supplied by caller).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_ELFCOMPRESS_H
#define MULIB_ELFCOMPRESS_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-bincursor.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_elfcompress_header(mulib_bincursor *c,unsigned bits,int be,uint64_t *size,uint64_t *align){if(!c||!size||!align||(bits!=32&&bits!=64))return 0;mulib_bincursor t=*c;uint64_t k,r;if(!mulib_bincursor_read(&t,4,be,&k)||k!=1)return 0;if(bits==64&&(!mulib_bincursor_read(&t,4,be,&r)||r))return 0;if(!mulib_bincursor_read(&t,bits/8,be,size)||!mulib_bincursor_read(&t,bits/8,be,align)||!*align||(*align&(*align-1)))return 0;*c=t;return 1;}
#ifdef __cplusplus
}
#endif
#endif
