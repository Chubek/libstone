/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-supersaw.h
 * Caller-backed detuned band-limited saw ensemble.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_SUPERSAW_H
#define MULIB_DSP_SUPERSAW_H
#include "mulib-dsp-oscillator.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline double mulib_dsp_supersaw(mulib_dsp_oscillator *o,size_t n,double hz,double rate,double cents){
    if(!n)return 0;
    double sum=0;for(size_t i=0;i<n;i++){double spread=n==1?0:2.0*i/(n-1)-1;o[i].wave=MULIB_DSP_SAW;sum+=mulib_dsp_oscillator_tick(o+i,hz*exp2(cents*spread/1200),rate);}return sum/n;
}
#ifdef __cplusplus
}
#endif
#endif
