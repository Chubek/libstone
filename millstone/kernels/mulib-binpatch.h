
/** @file mulib-binpatch.h
 * @brief Checked nonoverlapping batch patch (source must not alias destination).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_BINPATCH_H
#define MULIB_BINPATCH_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-binspan.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{size_t off,n;const unsigned char *p;} mulib_binpatch;
static inline int mulib_binpatch_apply(unsigned char *p,size_t n,const mulib_binpatch *a,size_t z){if(!p||(!a&&z))return 0;for(size_t i=0;i<z;i++){if(!a[i].p||!mulib_binspan_range(n,a[i].off,a[i].n))return 0;for(size_t j=0;j<i;j++)if(a[i].n&&a[j].n&&a[i].off<a[j].off+a[j].n&&a[j].off<a[i].off+a[i].n)return 0;}for(size_t i=0;i<z;i++)memcpy(p+a[i].off,a[i].p,a[i].n);return 1;}
#ifdef __cplusplus
}
#endif
#endif
