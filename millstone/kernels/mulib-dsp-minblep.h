/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-minblep.h
 * Insert a caller-generated minimum-phase band-limited step residual into a correction ring.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_MINBLEP_H
#define MULIB_DSP_MINBLEP_H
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
typedef struct{float *ring;size_t n,cursor;}mulib_dsp_minblep;
/* residual is the minimum-phase step minus the ideal unit step, oversampled. */
static inline bool mulib_dsp_minblep_insert(mulib_dsp_minblep *b,const float *residual,size_t length,size_t oversample,double fraction,float amplitude){
    if(!b||!b->ring||!b->n||!residual||length<2||!oversample||fraction<0||fraction>=1)return false;
    double p=fraction*oversample;for(size_t k=0;k<b->n&&p<(double)(length-1);k++,p+=oversample){size_t i=(size_t)p;b->ring[(b->cursor+k)%b->n]+=amplitude*(float)(residual[i]+(p-i)*(residual[i+1]-residual[i]));}return true;
}
static inline float mulib_dsp_minblep_tick(mulib_dsp_minblep *b){float v=b->ring[b->cursor];b->ring[b->cursor]=0;b->cursor=(b->cursor+1)%b->n;return v;}
/* Offline minimum-phase BLEP table via a real cepstrum. n power-of-two.
 * scratch is n complex elements; residual is n floats. */
static inline bool mulib_dsp_minblep_build(float *residual,mulib_dsp_stft_complex *scratch,size_t n,unsigned oversample){
    if(!residual||!scratch||n<8||(n&(n-1))||!oversample)return false;
    for(size_t i=0;i<n;i++){
        double t=(double)i-(double)(n-1)*.5,cut=1.0/oversample,a=.5*MULIB_DSP_TAU*t*cut;
        scratch[i].re=cut*(fabs(a)<1e-12?1:sin(a)/a)*(.5-.5*cos(MULIB_DSP_TAU*i/(n-1)));scratch[i].im=0;
    }
    if(!mulib_dsp_stft_fft(scratch,n,false))return false;
    for(size_t i=0;i<n;i++){scratch[i].re=log(fmax(1e-12,hypot(scratch[i].re,scratch[i].im)));scratch[i].im=0;}
    if(!mulib_dsp_stft_fft(scratch,n,true))return false;
    for(size_t i=1;i<n;i++){if(i<n/2)scratch[i].re*=2;else if(i>n/2)scratch[i].re=0;scratch[i].im=0;}
    if(!mulib_dsp_stft_fft(scratch,n,false))return false;
    for(size_t i=0;i<n;i++){double m=exp(scratch[i].re),a=scratch[i].im;scratch[i].re=m*cos(a);scratch[i].im=m*sin(a);}
    if(!mulib_dsp_stft_fft(scratch,n,true))return false;
    double sum=0;for(size_t i=0;i<n;i++)sum+=scratch[i].re;if(fabs(sum)<1e-12)return false;
    double step=0;for(size_t i=0;i<n;i++){step+=scratch[i].re/sum;residual[i]=(float)(step-1);}residual[n-1]=0;return true;
}
#ifdef __cplusplus
}
#endif
#endif
