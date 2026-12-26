/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-wavetable.h
 * Continuous phase with morphing between adjacent periodic tables.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_WAVETABLE_H
#define MULIB_MUSYNTH_WAVETABLE_H
#include "mulib-dsp-wavetable.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{mulib_dsp_phase phase;double position;}mulib_musynth_wavetable;
static inline double mulib_musynth_wavetable_tick(mulib_musynth_wavetable *s,const float *const *tables,size_t count,size_t length,double hz,double rate){
    if(!count||!length||rate<=0)return 0;
    double p=mulib_dsp_phase_tick(&s->phase,hz/rate),x=fmax(0,fmin(count-1,s->position));size_t i=(size_t)x,j=i+1<count?i+1:i;double a=mulib_dsp_wavetable(tables[i],length,p,true),b=mulib_dsp_wavetable(tables[j],length,p,true);return a+(b-a)*(x-i);
}
#ifdef __cplusplus
}
#endif
#endif
