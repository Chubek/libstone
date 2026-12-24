
/** @file mulib-symalias.h
 * @brief Alias chain resolution.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_SYMALIAS_H
#define MULIB_SYMALIAS_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_symalias_resolve(const size_t *a,size_t n,size_t i,size_t *r){if(!a||!r)return 0;for(size_t k=0;k<n&&i<n;k++){if(a[i]==SIZE_MAX){*r=i;return 1;}i=a[i];}return 0;}
#ifdef __cplusplus
}
#endif
#endif
