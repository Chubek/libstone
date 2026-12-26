/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-modmatrix.h
 * Accumulate a bounded modulation routing matrix.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_MODMATRIX_H
#define MULIB_DSP_MODMATRIX_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{size_t source,dest;double depth;}mulib_dsp_modroute;
static inline bool mulib_dsp_modmatrix(const mulib_dsp_modroute *r,size_t n,const double *src,size_t ns,double *dst,size_t nd){
    for(size_t i=0;i<n;i++)if(r[i].source>=ns||r[i].dest>=nd||!isfinite(r[i].depth))return false;
    for(size_t i=0;i<n;i++)dst[r[i].dest]+=r[i].depth*src[r[i].source];
    return true;
}
#ifdef __cplusplus
}
#endif
#endif
