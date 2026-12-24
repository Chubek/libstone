
/** @file mulib-machoreloc.h
 * @brief Decode nonscattered little-endian Mach-O relocation.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_MACHORELOC_H
#define MULIB_MACHORELOC_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint32_t address,symbol;unsigned pcrel,width,external,type;} mulib_machoreloc;
static inline int mulib_machoreloc_decode(uint32_t address,uint32_t info,mulib_machoreloc *r){if(!r||(address>>31))return 0;r->address=address;r->symbol=info&0xffffff;r->pcrel=(info>>24)&1;r->width=1u<<((info>>25)&3);r->external=(info>>27)&1;r->type=info>>28;return 1;}
#ifdef __cplusplus
}
#endif
#endif
