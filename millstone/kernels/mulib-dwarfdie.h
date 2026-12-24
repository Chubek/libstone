
/** @file mulib-dwarfdie.h
 * @brief Read a DIE abbreviation code (zero closes sibling list).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_DWARFDIE_H
#define MULIB_DWARFDIE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-bincursor.h"
#include "mulib-leb128.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_dwarfdie_code(mulib_bincursor *c,uint64_t *code){if(!c||!c->p||!code||c->i>c->n)return 0;size_t z;if(!mulib_leb128_decode(c->p+c->i,c->n-c->i,code,&z))return 0;c->i+=z;return 1;}
#ifdef __cplusplus
}
#endif
#endif
