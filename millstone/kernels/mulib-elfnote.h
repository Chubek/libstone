
/** @file mulib-elfnote.h
 * @brief Read next ELF note in specified endianness (4-byte alignment).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_ELFNOTE_H
#define MULIB_ELFNOTE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-bincursor.h"
#include "mulib-binview.h"
#include "mulib-binalign.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_elfnote_next(mulib_bincursor *c,mulib_binview *name,mulib_binview *desc,uint32_t *type,int be){if(!c||!name||!desc||!type)return 0;mulib_bincursor t=*c;uint64_t a,d,k,x,y;if(!mulib_bincursor_read(&t,4,be,&a)||!mulib_bincursor_read(&t,4,be,&d)||!mulib_bincursor_read(&t,4,be,&k)||!mulib_binalign_up(a,4,&x)||!mulib_binalign_up(d,4,&y)||x>t.n-t.i||y>t.n-t.i-x)return 0;name->p=t.p+t.i;name->n=(size_t)a;desc->p=t.p+t.i+x;desc->n=(size_t)d;*type=(uint32_t)k;t.i+=(size_t)(x+y);*c=t;return 1;}
#ifdef __cplusplus
}
#endif
#endif
