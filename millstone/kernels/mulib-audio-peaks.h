/* SPDX-License-Identifier: MIT
 * @file mulib-audio-peaks.h
 * Min/max waveform cache building and merging to coarser levels.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PEAKS_H
#define MULIB_AUDIO_PEAKS_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{float min,max;}mulib_audio_peak_pair;
static inline size_t mulib_audio_peaks(mulib_audio_peak_pair *out,size_t cap,const float *x,size_t n,size_t bucket){if(!bucket)return 0;size_t k=0;for(size_t i=0;i<n&&k<cap;){size_t len=bucket<n-i?bucket:n-i;float a=x[i],b=x[i];for(size_t j=1;j<len;j++){a=fminf(a,x[i+j]);b=fmaxf(b,x[i+j]);}out[k].min=a;out[k++].max=b;i+=len;}return k;}
static inline size_t mulib_audio_peaks_merge(mulib_audio_peak_pair *out,size_t cap,const mulib_audio_peak_pair *in,size_t n){size_t k=0;for(size_t i=0;i<n&&k<cap;i+=2){out[k]=in[i];if(i+1<n){out[k].min=fminf(out[k].min,in[i+1].min);out[k].max=fmaxf(out[k].max,in[i+1].max);}++k;}return k;}
#ifdef __cplusplus
}
#endif
#endif
