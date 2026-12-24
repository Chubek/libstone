
/** @file mulib-relocexpr.h
 * @brief Evaluate modulo-64 ABS, PC and base-relative expressions.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_RELOCEXPR_H
#define MULIB_RELOCEXPR_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_relocexpr_eval(unsigned k,uint64_t s,int64_t a,uint64_t p,uint64_t base,uint64_t *r){if(!r||k>2)return 0;*r=(k==2?base:s)+(uint64_t)a-(k==1?p:0);return 1;}
#ifdef __cplusplus
}
#endif
#endif
