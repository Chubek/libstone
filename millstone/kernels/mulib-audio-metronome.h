/* SPDX-License-Identifier: MIT
 * @file mulib-audio-metronome.h
 * Sample-accurate beat click generation at constant tempo, accented downbeats.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_METRONOME_H
#define MULIB_AUDIO_METRONOME_H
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
typedef struct{double phase,remaining;unsigned beat;double osc;}mulib_audio_metronome;
static inline double mulib_audio_metronome_tick(mulib_audio_metronome *s,double rate,double bpm,unsigned beats){
    if(rate<=0||bpm<=0||!beats)return 0;
    if(s->phase>=1||s->remaining<0){s->phase-=floor(s->phase);s->remaining=rate*.035;s->beat=(s->beat+1)%beats;s->osc=0;}
    double f=s->beat?1000:1600,y=0;if(s->remaining>0){y=sin(MULIB_DSP_TAU*s->osc)*s->remaining/(rate*.035);s->osc=mulib_dsp_phase_wrap(s->osc+f/rate);s->remaining-=1;}s->phase+=bpm/(60*rate);return y;
}
#ifdef __cplusplus
}
#endif
#endif
