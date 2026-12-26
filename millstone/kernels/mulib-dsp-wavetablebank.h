/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-wavetablebank.h
 * Additive harmonic band-limited table generation and frequency-dependent table selection.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_WAVETABLEBANK_H
#define MULIB_DSP_WAVETABLEBANK_H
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
typedef struct{const float *samples;size_t size,harmonics;}mulib_dsp_wavetable_entry;
static inline bool mulib_dsp_wavetablebank_build(float *out,size_t n,const double *amplitude,size_t harmonics){
    if(!out||!amplitude||n<2||harmonics>=n/2)return false;
    for(size_t i=0;i<n;i++){double sum=0;for(size_t h=1;h<=harmonics;h++)sum+=amplitude[h-1]*sin(MULIB_DSP_TAU*h*i/n);out[i]=(float)sum;}return true;
}
static inline const mulib_dsp_wavetable_entry *mulib_dsp_wavetablebank_pick(const mulib_dsp_wavetable_entry *bank,size_t n,double hz,double rate){
    const mulib_dsp_wavetable_entry *best=NULL;
    for(size_t i=0;i<n;i++)if(bank[i].harmonics*hz<rate*.5&&(!best||best->harmonics<bank[i].harmonics))best=bank+i;
    return best;
}
#ifdef __cplusplus
}
#endif
#endif
