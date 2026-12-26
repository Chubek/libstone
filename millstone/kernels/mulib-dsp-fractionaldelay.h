/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-fractionaldelay.h
 * Persistent fractional delay with linear interpolation; delay in [1,n-1].
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_FRACTIONALDELAY_H
#define MULIB_DSP_FRACTIONALDELAY_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{float *ring;size_t n,cursor;}mulib_dsp_fractionaldelay;
static inline float mulib_dsp_fractionaldelay_read(const mulib_dsp_fractionaldelay *s,double delay){
    if(s->n<2||!isfinite(delay)||delay<1||delay>s->n-1)return 0;
    size_t d=(size_t)delay,i=(s->cursor+s->n-d)%s->n,j=(i+s->n-1)%s->n;
    return (float)(s->ring[i]+(delay-d)*(s->ring[j]-s->ring[i]));
}
static inline void mulib_dsp_fractionaldelay_write(mulib_dsp_fractionaldelay *s,float x){s->ring[s->cursor]=x;s->cursor=(s->cursor+1)%s->n;}
static inline float mulib_dsp_fractionaldelay_tick(mulib_dsp_fractionaldelay *s,float x,double delay){float y=mulib_dsp_fractionaldelay_read(s,delay);mulib_dsp_fractionaldelay_write(s,x);return y;}
#ifdef __cplusplus
}
#endif
#endif
