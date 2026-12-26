/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-convolution.h
 * Streaming direct FIR convolution using caller-backed circular history.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_CONVOLUTION_H
#define MULIB_DSP_CONVOLUTION_H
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
typedef struct{const float *impulse;float *history;size_t n,cursor;}mulib_dsp_convolution;
static inline float mulib_dsp_convolution_tick(mulib_dsp_convolution *s,float x){
    if(!s->n)return 0;
    s->history[s->cursor]=x;double sum=0;size_t p=s->cursor;
    for(size_t i=0;i<s->n;i++){sum+=s->impulse[i]*s->history[p];p=p?p-1:s->n-1;}s->cursor=(s->cursor+1)%s->n;return (float)sum;
}
/* Uniform partitioned convolution. All arrays are caller-backed. fft size is
 * 2*block, block a power of two. H and X each have partitions*2*block bins.
 * Overlap has block samples; accumulator has 2*block bins.
 * Prepare is control-thread only; process accepts one complete block. */
typedef struct {
    mulib_dsp_stft_complex *h,*x,*acc;
    float *overlap;
    size_t block,partitions,cursor;
} mulib_dsp_partitioned_convolution;
static inline bool mulib_dsp_partitioned_prepare(mulib_dsp_partitioned_convolution *s,const float *ir,size_t length){
    if(!s||!s->block||s->block&(s->block-1)||s->block>SIZE_MAX/2||!s->partitions||!length||!ir||
       s->partitions>SIZE_MAX/(2*s->block)/sizeof(*s->h)||length/s->block+(length%s->block!=0)>s->partitions||
       !s->h||!s->x||!s->acc||!s->overlap)return false;
    size_t n=2*s->block;
    memset(s->h,0,s->partitions*n*sizeof(*s->h));memset(s->x,0,s->partitions*n*sizeof(*s->x));memset(s->overlap,0,s->block*sizeof(*s->overlap));s->cursor=0;
    for(size_t p=0;p<s->partitions;p++){
        mulib_dsp_stft_complex *h=s->h+p*n;
        for(size_t j=0;j<s->block&&p*s->block+j<length;j++)h[j].re=ir[p*s->block+j];
        if(!mulib_dsp_stft_fft(h,n,false))return false;
    }
    return true;
}
static inline bool mulib_dsp_partitioned_process(mulib_dsp_partitioned_convolution *s,const float *input,float *out){
    size_t n=2*s->block;mulib_dsp_stft_complex *x=s->x+s->cursor*n;
    memset(x,0,n*sizeof(*x));for(size_t i=0;i<s->block;i++)x[i].re=input[i];
    if(!mulib_dsp_stft_fft(x,n,false))return false;
    memset(s->acc,0,n*sizeof(*s->acc));
    for(size_t p=0;p<s->partitions;p++){
        const mulib_dsp_stft_complex *a=s->h+p*n,*b=s->x+((s->cursor+s->partitions-p)%s->partitions)*n;
        for(size_t j=0;j<n;j++){s->acc[j].re+=a[j].re*b[j].re-a[j].im*b[j].im;s->acc[j].im+=a[j].re*b[j].im+a[j].im*b[j].re;}
    }
    if(!mulib_dsp_stft_fft(s->acc,n,true))return false;
    for(size_t j=0;j<s->block;j++){out[j]=(float)(s->acc[j].re+s->overlap[j]);s->overlap[j]=(float)s->acc[j+s->block].re;}
    s->cursor=(s->cursor+1)%s->partitions;return true;
}
#ifdef __cplusplus
}
#endif
#endif
