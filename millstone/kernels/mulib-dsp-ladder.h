/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-ladder.h
 * Four nonlinear one-pole stages with bounded resonance feedback (explicit discretization).
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_LADDER_H
#define MULIB_DSP_LADDER_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{double z[4],coefficient,resonance;}mulib_dsp_ladder;
static inline double mulib_dsp_ladder_tick(mulib_dsp_ladder *s,double x){
    double y=tanh(x-fmin(3.9,fmax(0,s->resonance))*s->z[3]),g=fmin(.5,fmax(0,s->coefficient));
    for(unsigned i=0;i<4;i++){s->z[i]+=g*(y-tanh(s->z[i]));y=tanh(s->z[i]);}return s->z[3];
}
#ifdef __cplusplus
}
#endif
#endif
