
/** @file mulib-linkregion.h
 * @brief Allocate bounded aligned MEMORY region space.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKREGION_H
#define MULIB_LINKREGION_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-binalign.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t base,size,used;} mulib_linkregion;
static inline int mulib_linkregion_alloc(mulib_linkregion *r,uint64_t n,uint64_t align,uint64_t *addr){if(!r||!addr||r->used>r->size||r->base>UINT64_MAX-r->size)return 0;uint64_t a;if(!mulib_binalign_up(r->base+r->used,align,&a)||a>r->base+r->size||n>r->base+r->size-a)return 0;r->used=a-r->base+n;*addr=a;return 1;}
#ifdef __cplusplus
}
#endif
#endif
