/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-oversample.h
 * Offline integer-ratio band-limited up/downsampling. Separate input and output buffers.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_OVERSAMPLE_H
#define MULIB_DSP_OVERSAMPLE_H
#include "mulib-dsp-sinc.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline bool mulib_dsp_oversample_up(float *out,size_t cap,const float *in,size_t n,unsigned ratio,unsigned radius){
    if(!out||!in||!n||!ratio||!radius||n>cap/ratio)return false;
    for(size_t i=0;i<n*ratio;i++)out[i]=(float)mulib_dsp_sinc_at(in,n,fmin(n-1,(double)i/ratio),radius,1);
    return true;
}
static inline bool mulib_dsp_oversample_down(float *out,size_t cap,const float *in,size_t n,unsigned ratio,unsigned radius){
    if(!out||!in||!ratio||!radius||!n||n/ratio>cap)return false;
    for(size_t i=0;i<n/ratio;i++)out[i]=(float)mulib_dsp_sinc_at(in,n,(double)i*ratio,radius,1.0/ratio);
    return true;
}
#ifdef __cplusplus
}
#endif
#endif
