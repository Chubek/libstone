/* SPDX-License-Identifier: MIT
 * @file mulib-audio-vocoder.h
 * Filter-bank envelope-transfer vocoder.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_VOCODER_H
#define MULIB_AUDIO_VOCODER_H
#include "mulib-dsp-svf.h"
#include "mulib-dsp-follower.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{mulib_dsp_svf mod,carrier;mulib_dsp_follower env;}mulib_audio_vocoder_band;
static inline double mulib_audio_vocoder(mulib_audio_vocoder_band *b,size_t n,double modulator,double carrier){double y=0;for(size_t i=0;i<n;i++)y+=mulib_dsp_follower_tick(&b[i].env,mulib_dsp_svf_tick(&b[i].mod,modulator).band)*mulib_dsp_svf_tick(&b[i].carrier,carrier).band;return y;}
#ifdef __cplusplus
}
#endif
#endif
