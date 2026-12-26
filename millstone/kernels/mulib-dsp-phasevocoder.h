/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-phasevocoder.h
 * Per-bin phase unwrapping and synthesis phase propagation for arbitrary hop ratios.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_PHASEVOCODER_H
#define MULIB_DSP_PHASEVOCODER_H
#include "mulib-dsp-stft.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline void mulib_dsp_phasevocoder(mulib_dsp_stft_complex *bins,size_t n,double *previous,double *phase,size_t fft_size,double analysis_hop,double synthesis_hop,bool first){
    if(!fft_size||!isfinite(analysis_hop)||analysis_hop<=0||!isfinite(synthesis_hop)||synthesis_hop<=0)return;
    for(size_t k=0;k<n;k++){double p=atan2(bins[k].im,bins[k].re),m=hypot(bins[k].re,bins[k].im),omega=MULIB_DSP_TAU*k/fft_size;if(first)phase[k]=p;else{double delta=remainder(p-previous[k]-omega*analysis_hop,MULIB_DSP_TAU);phase[k]=remainder(phase[k]+synthesis_hop*(omega+delta/analysis_hop),MULIB_DSP_TAU);}previous[k]=p;bins[k].re=m*cos(phase[k]);bins[k].im=m*sin(phase[k]);}
}
#ifdef __cplusplus
}
#endif
#endif
