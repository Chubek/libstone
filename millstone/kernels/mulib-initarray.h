
/** @file mulib-initarray.h
 * @brief Run trusted constructor or destructor callbacks in order.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_INITARRAY_H
#define MULIB_INITARRAY_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_initarray_run(void (*const *f)(void),size_t n,int reverse){if(!f&&n)return 0;for(size_t i=0;i<n;i++)if(!f[i])return 0;for(size_t i=0;i<n;i++)f[reverse?n-1-i:i]();return 1;}
#ifdef __cplusplus
}
#endif
#endif
