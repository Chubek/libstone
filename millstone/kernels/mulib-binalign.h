
/** @file mulib-binalign.h
 * @brief Power-of-two alignment.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_BINALIGN_H
#define MULIB_BINALIGN_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_binalign_up(uint64_t a,uint64_t k,uint64_t *r){if(!r||!k||(k&(k-1))||a>UINT64_MAX-(k-1))return 0;*r=(a+k-1)&~(k-1);return 1;}
#ifdef __cplusplus
}
#endif
#endif
