
/** @file mulib-dwarf.h
 * @brief Read DWARF 32/64 initial unit length and bounded payload.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_DWARF_H
#define MULIB_DWARF_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-bincursor.h"
#include "mulib-binview.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_dwarf_unit(mulib_bincursor *c,int be,mulib_binview *unit,unsigned *offset_width){if(!c||!unit||!offset_width)return 0;mulib_bincursor t=*c;uint64_t z;if(!mulib_bincursor_read(&t,4,be,&z))return 0;unsigned w=4;if(z==UINT32_MAX){if(!mulib_bincursor_read(&t,8,be,&z))return 0;w=8;}else if(z>=0xfffffff0u)return 0;if(z>t.n-t.i)return 0;unit->p=t.p+t.i;unit->n=(size_t)z;t.i+=(size_t)z;*offset_width=w;*c=t;return 1;}
#ifdef __cplusplus
}
#endif
#endif
