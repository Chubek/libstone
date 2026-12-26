/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-stft.h
 * Radix-2 complex FFT and real-window analysis/synthesis; caller supplies scratch.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_STFT_H
#define MULIB_DSP_STFT_H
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
typedef struct{double re,im;}mulib_dsp_stft_complex;
static inline bool mulib_dsp_stft_fft(mulib_dsp_stft_complex *a,size_t n,bool inverse){
    if(!n||(n&(n-1)))return false;
    for(size_t i=1,j=0;i<n;i++){size_t bit=n>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;if(i<j){mulib_dsp_stft_complex t=a[i];a[i]=a[j];a[j]=t;}}
    for(size_t len=2;len<=n;){double angle=(inverse?1:-1)*MULIB_DSP_TAU/len;for(size_t i=0;i<n;i+=len)for(size_t k=0;k<len/2;k++){double c=cos(k*angle),s=sin(k*angle);mulib_dsp_stft_complex x=a[i+k],y=a[i+k+len/2];double r=c*y.re-s*y.im,im=s*y.re+c*y.im;a[i+k].re=x.re+r;a[i+k].im=x.im+im;a[i+k+len/2].re=x.re-r;a[i+k+len/2].im=x.im-im;}if(len==n)break;len*=2;}
    if(inverse)for(size_t i=0;i<n;i++){a[i].re/=n;a[i].im/=n;}
    return true;
}
static inline bool mulib_dsp_stft_analyze(mulib_dsp_stft_complex *a,const float *x,const float *window,size_t n){if(!n||(n&(n-1)))return false;for(size_t i=0;i<n;i++){a[i].re=x[i]*(window?window[i]:1);a[i].im=0;}return mulib_dsp_stft_fft(a,n,false);}
static inline bool mulib_dsp_stft_synthesize(float *out,mulib_dsp_stft_complex *a,const float *window,size_t n){if(!mulib_dsp_stft_fft(a,n,true))return false;for(size_t i=0;i<n;i++)out[i]+=(float)(a[i].re*(window?window[i]:1));return true;}
#ifdef __cplusplus
}
#endif
#endif
