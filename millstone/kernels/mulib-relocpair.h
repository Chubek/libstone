
/** @file mulib-relocpair.h
 * @brief RISC-V rounded HI20 and LO12 split.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_RELOCPAIR_H
#define MULIB_RELOCPAIR_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_relocpair_riscv(int64_t v,int32_t *hi,int32_t *lo){if(!hi||!lo||v<INT32_MIN||v>INT32_MAX-2048)return 0;int64_t h=(v+2048)/4096;if(v+2048<0&&(v+2048)%4096)h--;*hi=(int32_t)h;*lo=(int32_t)(v-h*4096);return 1;}
#ifdef __cplusplus
}
#endif
#endif
