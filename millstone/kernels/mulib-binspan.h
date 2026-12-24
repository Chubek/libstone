
/** @file mulib-binspan.h
 * @brief Checked range and addition.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_BINSPAN_H
#define MULIB_BINSPAN_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_binspan_range(size_t n,size_t o,size_t z){return o<=n&&z<=n-o;}
static inline int mulib_binspan_add(size_t a,size_t b,size_t *r){if(!r||b>SIZE_MAX-a)return 0;*r=a+b;return 1;}
#ifdef __cplusplus
}
#endif
#endif
