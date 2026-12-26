/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-additive.h
 * Phase-continuous inharmonic or harmonic partial bank; skip partials at Nyquist.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_ADDITIVE_H
#define MULIB_MUSYNTH_ADDITIVE_H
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
typedef struct{mulib_dsp_phase phase;double ratio,gain;}mulib_musynth_partial;
static inline double mulib_musynth_additive(mulib_musynth_partial *p,size_t n,double hz,double rate){double y=0;for(size_t i=0;i<n;i++){double f=p[i].ratio*hz;if(f>=0&&f<rate/2)y+=p[i].gain*sin(MULIB_DSP_TAU*mulib_dsp_phase_tick(&p[i].phase,f/rate));}return y;}
#ifdef __cplusplus
}
#endif
#endif
