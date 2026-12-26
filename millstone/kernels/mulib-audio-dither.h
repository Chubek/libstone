/* SPDX-License-Identifier: MIT
 * @file mulib-audio-dither.h
 * Deterministic TPDF dither with optional first-order error feedback and signed PCM quantization.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_DITHER_H
#define MULIB_AUDIO_DITHER_H
#include "mulib-dsp-noise.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{mulib_dsp_noise noise;double error;}mulib_audio_dither;
static inline int32_t mulib_audio_dither_quantize(mulib_audio_dither *s,double x,unsigned bits,double shaping){
    if(bits<2||bits>32||!isfinite(x))return 0;
    double scale=ldexp(1.0,(int)bits-1),noise=.5*(mulib_dsp_noise_white(&s->noise)+mulib_dsp_noise_white(&s->noise)),v=x*scale+shaping*s->error,q=fmax(-scale,fmin(scale-1,round(v+noise)));s->error=v-q;return (int32_t)q;
}
#ifdef __cplusplus
}
#endif
#endif
