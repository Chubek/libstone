
/** @file mulib-coffreloc.h
 * @brief Ordinary COFF relocation record reader.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_COFFRELOC_H
#define MULIB_COFFRELOC_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-bincursor.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_coffreloc_read(mulib_bincursor *c,uint32_t *off,uint32_t *sym,uint16_t *type){if(!c||!off||!sym||!type)return 0;mulib_bincursor t=*c;uint64_t a,b,d;if(!mulib_bincursor_read(&t,4,0,&a)||!mulib_bincursor_read(&t,4,0,&b)||!mulib_bincursor_read(&t,2,0,&d))return 0;*off=(uint32_t)a;*sym=(uint32_t)b;*type=(uint16_t)d;*c=t;return 1;}
#ifdef __cplusplus
}
#endif
#endif
