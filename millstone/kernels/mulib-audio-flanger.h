/* SPDX-License-Identifier: MIT
 * @file mulib-audio-flanger.h
 * Modulated short feedback delay.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_FLANGER_H
#define MULIB_AUDIO_FLANGER_H
#include "mulib-dsp-fractionaldelay.h"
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
typedef struct{mulib_dsp_fractionaldelay delay;mulib_dsp_phase phase;double speed,base,depth;float feedback,wet;}mulib_audio_flanger;
static inline float mulib_audio_flanger_tick(mulib_audio_flanger *s,float x){double p=mulib_dsp_phase_tick(&s->phase,s->speed);float y=mulib_dsp_fractionaldelay_read(&s->delay,s->base+s->depth*sin(MULIB_DSP_TAU*p));mulib_dsp_fractionaldelay_write(&s->delay,x+s->feedback*y);return x*(1-s->wet)+s->wet*y;}
#ifdef __cplusplus
}
#endif
#endif
