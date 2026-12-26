/* SPDX-License-Identifier: MIT
 * @file mulib-audio-pitchshift.h
 * Dual-read-head delay pitch shifter with triangular crossfades (time-domain).
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PITCHSHIFT_H
#define MULIB_AUDIO_PITCHSHIFT_H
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
typedef struct{mulib_dsp_fractionaldelay line;mulib_dsp_phase phase;double span,ratio;}mulib_audio_pitchshift;
static inline float mulib_audio_pitchshift_tick(mulib_audio_pitchshift *s,float x){
    if(s->line.n<3||!isfinite(s->span)||s->span<=0||s->span>s->line.n-2||!isfinite(s->ratio))return x;
    double p=mulib_dsp_phase_tick(&s->phase,(1-s->ratio)/s->span),q=mulib_dsp_phase_wrap(p+.5),w=1-fabs(2*p-1);
    float a=mulib_dsp_fractionaldelay_read(&s->line,1+p*s->span),b=mulib_dsp_fractionaldelay_read(&s->line,1+q*s->span);
    mulib_dsp_fractionaldelay_write(&s->line,x);return (float)(w*a+(1-w)*b);
}
#ifdef __cplusplus
}
#endif
#endif
