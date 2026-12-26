/* SPDX-License-Identifier: MIT
 * @file mulib-audio-crossfade.h
 * Linear or equal-power crossfade between matching PCM buffers.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_CROSSFADE_H
#define MULIB_AUDIO_CROSSFADE_H
#include "mulib-dsp-phase.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline void mulib_audio_crossfade(float *out,const float *a,const float *b,size_t frames,size_t channels,bool equal_power){for(size_t i=0;i<frames;i++){double t=frames>1?(double)i/(frames-1):1,x=equal_power?cos(t*MULIB_DSP_TAU/4):1-t,y=equal_power?sin(t*MULIB_DSP_TAU/4):t;for(size_t c=0;c<channels;c++)out[i*channels+c]=(float)(x*a[i*channels+c]+y*b[i*channels+c]);}}
#ifdef __cplusplus
}
#endif
#endif
