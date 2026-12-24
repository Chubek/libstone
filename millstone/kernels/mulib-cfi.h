
/** @file mulib-cfi.h
 * @brief Apply primary DW_CFA_advance_loc instruction.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_CFI_H
#define MULIB_CFI_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_cfi_advance(unsigned op,uint64_t factor,uint64_t *pc){if(!pc||(op&0xc0)!=0x40)return 0;uint64_t n=op&63;if(n&&factor>(UINT64_MAX-*pc)/n)return 0;*pc+=n*factor;return 1;}
#ifdef __cplusplus
}
#endif
#endif
