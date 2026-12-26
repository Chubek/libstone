/* SPDX-License-Identifier: MIT
 * @file mulib-audio-chorus.h
 * Multi-tap chorus with independently phased modulated delay voices.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_CHORUS_H
#define MULIB_AUDIO_CHORUS_H
#include "mulib-dsp-phase.h"
#include "mulib-dsp-fractionaldelay.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{double phase,step,base,depth,gain;}mulib_audio_chorus_tap;
static inline float mulib_audio_chorus_tick(mulib_dsp_fractionaldelay *line,mulib_audio_chorus_tap *taps,size_t n,float x,float wet){
    double y=0;for(size_t i=0;i<n;i++){mulib_audio_chorus_tap *t=taps+i;y+=t->gain*mulib_dsp_fractionaldelay_read(line,t->base+t->depth*sin(MULIB_DSP_TAU*t->phase));t->phase=mulib_dsp_phase_wrap(t->phase+t->step);}mulib_dsp_fractionaldelay_write(line,x);return (float)((1-wet)*x+wet*y);
}
#ifdef __cplusplus
}
#endif
#endif
