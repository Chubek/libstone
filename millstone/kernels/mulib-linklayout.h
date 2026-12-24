
/** @file mulib-linklayout.h
 * @brief Aligned output section placement with maximum extent.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKLAYOUT_H
#define MULIB_LINKLAYOUT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-binlayout.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linklayout_plan(mulib_binlayout *a,size_t n,uint64_t base,uint64_t limit,uint64_t *end){if(!end||(!a&&n))return 0;uint64_t c=base;for(size_t i=0;i<n;i++){uint64_t v;if(!mulib_binalign_up(c,a[i].align,&v)||v>limit||a[i].size>limit-v)return 0;c=v+a[i].size;}return mulib_binlayout_plan(a,n,base,end);}
#ifdef __cplusplus
}
#endif
#endif
