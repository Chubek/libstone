/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-wavetable.h
 * Periodic linear or cubic interpolation of caller-supplied samples.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_WAVETABLE_H
#define MULIB_DSP_WAVETABLE_H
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
static inline double mulib_dsp_wavetable(const float *table,size_t n,double p,bool cubic){
    if(!table||!n||!isfinite(p))return 0;
    double x=mulib_dsp_phase_wrap(p)*n;size_t i=(size_t)x%n,j=(i+1)%n;double t=x-floor(x),b=table[i],c=table[j];
    if(!cubic)return b+(c-b)*t;
    double a=table[(i+n-1)%n],d=table[(j+1)%n];
    return b+.5*t*(c-a+t*(2*a-5*b+4*c-d+t*(3*(b-c)+d-a)));
}
#ifdef __cplusplus
}
#endif
#endif
