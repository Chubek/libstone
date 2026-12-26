/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-svf.h
 * Topology-preserving transform state-variable filter, simultaneous LP/BP/HP.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_SVF_H
#define MULIB_DSP_SVF_H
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
typedef struct{double ic1,ic2,g,k;}mulib_dsp_svf;
typedef struct{double low,band,high;}mulib_dsp_svf_output;
static inline bool mulib_dsp_svf_set(mulib_dsp_svf *s,double rate,double hz,double q){
    if(!s||!isfinite(rate)||!isfinite(hz)||!isfinite(q)||rate<=0||hz<=0||hz>=rate*.5||q<=0)return false;
    s->g=tan(.5*MULIB_DSP_TAU*hz/rate);s->k=1/q;return true;
}
static inline mulib_dsp_svf_output mulib_dsp_svf_tick(mulib_dsp_svf *s,double x){
    double a=1/(1+s->g*(s->g+s->k)),v3=x-s->ic2,v1=a*(s->ic1+s->g*v3),v2=s->ic2+s->g*v1;
    s->ic1=2*v1-s->ic1;s->ic2=2*v2-s->ic2;mulib_dsp_svf_output o={v2,v1,x-s->k*v1-v2};return o;
}
#ifdef __cplusplus
}
#endif
#endif
