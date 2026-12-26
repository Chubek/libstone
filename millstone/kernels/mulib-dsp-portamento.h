/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-portamento.h
 * Pitch glide in semitones with a linear sample ramp.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_PORTAMENTO_H
#define MULIB_DSP_PORTAMENTO_H
#include "mulib-audio-smoothing.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{mulib_audio_smoothing pitch;}mulib_dsp_portamento;
static inline void mulib_dsp_portamento_to(mulib_dsp_portamento *p,double pitch,size_t frames){mulib_audio_smoothing_set(&p->pitch,pitch,frames);}
static inline double mulib_dsp_portamento_hz(mulib_dsp_portamento *p){return 440*exp2((mulib_audio_smoothing_tick(&p->pitch)-69)/12);}
#ifdef __cplusplus
}
#endif
#endif
