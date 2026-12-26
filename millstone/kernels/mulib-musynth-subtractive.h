/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-subtractive.h
 * Two oscillator subtractive voice with resonant filter and amplitude ADSR.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_SUBTRACTIVE_H
#define MULIB_MUSYNTH_SUBTRACTIVE_H
#include "mulib-dsp-oscillator.h"
#include "mulib-dsp-svf.h"
#include "mulib-dsp-adsr.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{mulib_dsp_oscillator osc[2];mulib_dsp_svf filter;mulib_dsp_adsr amp;double detune,mix;}mulib_musynth_subtractive;
static inline double mulib_musynth_subtractive_tick(mulib_musynth_subtractive *s,double hz,double rate){
    double x=(1-s->mix)*mulib_dsp_oscillator_tick(s->osc,hz,rate)+s->mix*mulib_dsp_oscillator_tick(s->osc+1,hz*exp2(s->detune/1200),rate);
    return mulib_dsp_svf_tick(&s->filter,x).low*mulib_dsp_adsr_tick(&s->amp);
}
#ifdef __cplusplus
}
#endif
#endif
