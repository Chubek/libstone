/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-spectral.h
 * Inverse real-spectrum synthesis and overlap-add using supplied bin magnitudes/phases.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_SPECTRAL_H
#define MULIB_MUSYNTH_SPECTRAL_H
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
static inline bool mulib_musynth_spectral(float *out,size_t n,const double *mag,const double *phase,const float *window){
    if(!out||!mag||!phase||n<2)return false;
    for(size_t t=0;t<n;t++){double y=mag[0]*cos(phase[0]);for(size_t k=1;k<=n/2;k++)y+=(k*2==n?1:2)*mag[k]*cos(MULIB_DSP_TAU*k*t/n+phase[k]);out[t]+=(float)(y/n*(window?window[t]:1));}return true;
}
#ifdef __cplusplus
}
#endif
#endif
