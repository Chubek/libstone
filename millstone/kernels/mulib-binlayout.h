
/** @file mulib-binlayout.h
 * @brief Sequential aligned placement.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_BINLAYOUT_H
#define MULIB_BINLAYOUT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-binalign.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t size,align,offset;} mulib_binlayout;
static inline int mulib_binlayout_plan(mulib_binlayout *a,size_t n,uint64_t base,uint64_t *end){if(!end||(!a&&n))return 0;uint64_t c=base,v;for(size_t i=0;i<n;i++){if(!mulib_binalign_up(c,a[i].align,&v)||a[i].size>UINT64_MAX-v)return 0;c=v+a[i].size;}c=base;for(size_t i=0;i<n;i++){if(!mulib_binalign_up(c,a[i].align,&v))return 0;a[i].offset=v;c=v+a[i].size;}*end=c;return 1;}
#ifdef __cplusplus
}
#endif
#endif
