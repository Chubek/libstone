/* SPDX-License-Identifier: MIT
 * @file mulib-audio-waveshaper.h
 * Transfer table waveshaping and polynomial soft clipping.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_WAVESHAPER_H
#define MULIB_AUDIO_WAVESHAPER_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline float mulib_audio_waveshaper_table(float x,const float *t,size_t n){if(!n||!isfinite(x))return 0;double p=(fmax(-1,fmin(1,x))+1)*.5*(n-1);size_t i=(size_t)p,j=i+1<n?i+1:i;return (float)(t[i]+(p-i)*(t[j]-t[i]));}
static inline float mulib_audio_waveshaper_cubic(float x){x=fmaxf(-1,fminf(1,x));return x*(1-x*x/3)*1.5f;}
#ifdef __cplusplus
}
#endif
#endif
