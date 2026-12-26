/* SPDX-License-Identifier: MIT
 * @file mulib-audio-denormal.h
 * Portable explicit subnormal suppression (no host floating-point mode changes).
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_DENORMAL_H
#define MULIB_AUDIO_DENORMAL_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#include <float.h>
#ifdef __cplusplus
extern "C" {
#endif
static inline float mulib_audio_denormal(float x){return fabsf(x)<FLT_MIN?copysignf(0,x):x;}
static inline void mulib_audio_denormal_block(float *x,size_t n){for(size_t i=0;i<n;i++)x[i]=mulib_audio_denormal(x[i]);}
#ifdef __cplusplus
}
#endif
#endif
