/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-sinc.h
 * Windowed-sinc interpolation with caller-specified half width and cutoff.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_SINC_H
#define MULIB_DSP_SINC_H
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
static inline double mulib_dsp_sinc_kernel(double x,double cutoff,double radius){
    double p=.5*MULIB_DSP_TAU*x*cutoff;return fabs(x)>=radius?0:cutoff*(fabs(p)<1e-12?1:sin(p)/p)*(.5+.5*cos(.5*MULIB_DSP_TAU*x/radius));
}
static inline double mulib_dsp_sinc_at(const float *x,size_t n,double p,unsigned radius,double cutoff){
    if(!x||!n||!radius||!isfinite(p)||p<0||p>n-1||!(cutoff>0&&cutoff<=1))return 0;
    size_t i=(size_t)p,lo=i>radius?i-radius:0,hi=radius>n-1-i?n-1:i+radius;double y=0,w=0;
    for(size_t j=lo;;j++){double k=mulib_dsp_sinc_kernel(p-j,cutoff,radius);y+=x[j]*k;w+=k;if(j==hi)break;}return fabs(w)>1e-12?y/w:0;
}
#ifdef __cplusplus
}
#endif
#endif
