/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-allpass.h
 * First-order and integer-delay allpass filters (absolute gain < 1).
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_ALLPASS_H
#define MULIB_DSP_ALLPASS_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{double z,g;}mulib_dsp_allpass;
static inline double mulib_dsp_allpass_tick(mulib_dsp_allpass *s,double x){double y=s->z-s->g*x;s->z=x+s->g*y;return y;}
static inline float mulib_dsp_allpass_delay(float *ring,size_t n,size_t *cursor,float x,float g){float y=ring[*cursor]-g*x;ring[*cursor]=x+g*y;*cursor=(*cursor+1)%n;return y;}
#ifdef __cplusplus
}
#endif
#endif
