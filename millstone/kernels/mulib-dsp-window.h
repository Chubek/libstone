/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-window.h
 * Hann, Hamming, Blackman, Kaiser and rectangular windows.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_WINDOW_H
#define MULIB_DSP_WINDOW_H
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
typedef enum{MULIB_DSP_RECT,MULIB_DSP_HANN,MULIB_DSP_HAMMING,MULIB_DSP_BLACKMAN,MULIB_DSP_KAISER}mulib_dsp_window_kind;
static inline double mulib_dsp_window_i0(double x){double t=1,y=1;for(unsigned k=1;k<40;k++){t*=x*x/(4.0*k*k);y+=t;if(t<y*1e-15)break;}return y;}
static inline double mulib_dsp_window(mulib_dsp_window_kind kind,size_t i,size_t n,double beta){if(n<2)return 1;double p=(double)i/(n-1),c=cos(MULIB_DSP_TAU*p);switch(kind){case MULIB_DSP_HANN:return .5-.5*c;case MULIB_DSP_HAMMING:return .54-.46*c;case MULIB_DSP_BLACKMAN:return .42-.5*c+.08*cos(2*MULIB_DSP_TAU*p);case MULIB_DSP_KAISER:return mulib_dsp_window_i0(beta*sqrt(fmax(0,1-(2*p-1)*(2*p-1))))/mulib_dsp_window_i0(beta);default:return 1;}}
#ifdef __cplusplus
}
#endif
#endif
