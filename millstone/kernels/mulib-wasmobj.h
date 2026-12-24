
/** @file mulib-wasmobj.h
 * @brief Read Wasm section envelope with unsigned LEB size.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_WASMOBJ_H
#define MULIB_WASMOBJ_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-bincursor.h"
#include "mulib-binview.h"
#include "mulib-leb128.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_wasmobj_next(mulib_bincursor *c,unsigned *id,mulib_binview *v){if(!c||!c->p||!id||!v||c->i>=c->n)return 0;size_t i=c->i;unsigned k=c->p[i++];uint64_t z;size_t u;if(!mulib_leb128_decode(c->p+i,c->n-i,&z,&u)||u>5||z>UINT32_MAX||z>c->n-i-u)return 0;v->p=c->p+i+u;v->n=(size_t)z;*id=k;c->i=i+u+(size_t)z;return 1;}
#ifdef __cplusplus
}
#endif
#endif
