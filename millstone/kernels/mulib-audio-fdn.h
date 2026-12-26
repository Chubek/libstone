/* SPDX-License-Identifier: MIT
 * @file mulib-audio-fdn.h
 * Four-line feedback-delay reverb with orthogonal Hadamard mixing.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_FDN_H
#define MULIB_AUDIO_FDN_H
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
typedef struct{mulib_dsp_fractionaldelay lines[4];double delays[4];float feedback;}mulib_audio_fdn;
static inline float mulib_audio_fdn_tick(mulib_audio_fdn *s,float x){float y[4];for(unsigned i=0;i<4;i++)y[i]=mulib_dsp_fractionaldelay_read(s->lines+i,s->delays[i]);float h[4]={y[0]+y[1]+y[2]+y[3],y[0]-y[1]+y[2]-y[3],y[0]+y[1]-y[2]-y[3],y[0]-y[1]-y[2]+y[3]};for(unsigned i=0;i<4;i++)mulib_dsp_fractionaldelay_write(s->lines+i,x+.5f*h[i]*s->feedback);return .25f*h[0];}
#ifdef __cplusplus
}
#endif
#endif
