
/** @file mulib-dwarfabbrev.h
 * @brief Read abbreviation header and child flag.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_DWARFABBREV_H
#define MULIB_DWARFABBREV_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-dwarfdie.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_dwarfabbrev_header(mulib_bincursor *c,uint64_t *code,uint64_t *tag,unsigned *children){if(!c||!code||!tag||!children)return 0;mulib_bincursor t=*c;if(!mulib_dwarfdie_code(&t,code))return 0;if(!*code){*tag=0;*children=0;*c=t;return 1;}if(!mulib_dwarfdie_code(&t,tag)||t.i>=t.n||t.p[t.i]>1)return 0;*children=t.p[t.i++];*c=t;return 1;}
#ifdef __cplusplus
}
#endif
#endif
