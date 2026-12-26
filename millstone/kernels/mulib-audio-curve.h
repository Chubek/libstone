/* SPDX-License-Identifier: MIT
 * @file mulib-audio-curve.h
 * Hold, linear, smoothstep and exponential interpolation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_CURVE_H
#define MULIB_AUDIO_CURVE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum{MULIB_AUDIO_CURVE_HOLD,MULIB_AUDIO_CURVE_LINEAR,MULIB_AUDIO_CURVE_SMOOTH,MULIB_AUDIO_CURVE_EXP}mulib_audio_curve_kind;
static inline double mulib_audio_curve(double a,double b,double t,mulib_audio_curve_kind kind){t=fmax(0,fmin(1,t));if(kind==MULIB_AUDIO_CURVE_HOLD)return t==1?b:a;if(kind==MULIB_AUDIO_CURVE_SMOOTH)t=t*t*(3-2*t);if(kind==MULIB_AUDIO_CURVE_EXP&&a>0&&b>0)return exp((1-t)*log(a)+t*log(b));return (1-t)*a+t*b;}
#ifdef __cplusplus
}
#endif
#endif
