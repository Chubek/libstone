/* SPDX-License-Identifier: MIT
 * @file mulib-audio-vibrato.h
 * Wet-only modulated fractional delay.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_VIBRATO_H
#define MULIB_AUDIO_VIBRATO_H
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
static inline float mulib_audio_vibrato(mulib_dsp_fractionaldelay *d,float x,double lfo,double base,double depth){return mulib_dsp_fractionaldelay_tick(d,x,base+depth*lfo);}
#ifdef __cplusplus
}
#endif
#endif
