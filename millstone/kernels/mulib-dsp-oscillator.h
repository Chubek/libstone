/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-oscillator.h
 * Persistent sine, triangle, band-limited saw and pulse oscillators.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_OSCILLATOR_H
#define MULIB_DSP_OSCILLATOR_H
#include "mulib-dsp-phase.h"
#include "mulib-dsp-polyblep.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum{MULIB_DSP_SINE,MULIB_DSP_TRIANGLE,MULIB_DSP_SAW,MULIB_DSP_PULSE}mulib_dsp_wave;
typedef struct{mulib_dsp_phase phase;mulib_dsp_wave wave;double width;}mulib_dsp_oscillator;
static inline double mulib_dsp_oscillator_tick(mulib_dsp_oscillator *o,double hz,double rate){
    if(!isfinite(hz)||!isfinite(rate)||rate<=0||hz<0||hz>=rate*.5)return 0;
    double dt=hz/rate,p=mulib_dsp_phase_tick(&o->phase,dt);
    switch(o->wave){case MULIB_DSP_SINE:return sin(MULIB_DSP_TAU*p);
    case MULIB_DSP_TRIANGLE:return 1-4*fabs(p-.5);
    case MULIB_DSP_SAW:return 2*p-1-mulib_dsp_polyblep(p,dt);
    case MULIB_DSP_PULSE:{double w=fmin(.999,fmax(.001,o->width));return (p<w?1:-1)+mulib_dsp_polyblep(p,dt)-mulib_dsp_polyblep(mulib_dsp_phase_wrap(p-w),dt);}
    default:return 0;}
}
#ifdef __cplusplus
}
#endif
#endif
