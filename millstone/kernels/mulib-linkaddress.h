
/** @file mulib-linkaddress.h
 * @brief Translate VMA into LMA within a region.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKADDRESS_H
#define MULIB_LINKADDRESS_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linkaddress_translate(uint64_t vma,uint64_t vbase,uint64_t lbase,uint64_t size,uint64_t *lma){if(!lma||vma<vbase||vma-vbase>=size||vma-vbase>UINT64_MAX-lbase)return 0;*lma=lbase+vma-vbase;return 1;}
#ifdef __cplusplus
}
#endif
#endif
