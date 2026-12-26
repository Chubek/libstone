/* SPDX-License-Identifier: MIT
 * @file mulib-audio-pitchdetect.h
 * Normalized autocorrelation pitch estimate with local-peak selection and interpolation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PITCHDETECT_H
#define MULIB_AUDIO_PITCHDETECT_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline double mulib_audio_pitchdetect_corr(const float *x,size_t n,size_t lag){double ab=0,aa=0,bb=0;for(size_t i=0;i<n-lag;i++){double a=x[i],b=x[i+lag];ab+=a*b;aa+=a*a;bb+=b*b;}return aa>0&&bb>0?ab/sqrt(aa*bb):0;}
static inline double mulib_audio_pitchdetect(const float *x,size_t n,double rate,size_t lo,size_t hi,double threshold,double *confidence){
    if(!lo||n<3||hi<=lo||hi>=n-1||rate<=0)return 0;
    double best=threshold;size_t lag=0;for(size_t i=lo;i<=hi;i++){double c=mulib_audio_pitchdetect_corr(x,n,i);if(c>=best&&c>=mulib_audio_pitchdetect_corr(x,n,i-1)&&c>=mulib_audio_pitchdetect_corr(x,n,i+1)){if(lag&&c<best+.02)continue;best=c;lag=i;}}
    if(confidence)*confidence=lag?best:0;
    if(!lag)return 0;
    double a=mulib_audio_pitchdetect_corr(x,n,lag-1),b=best,c=mulib_audio_pitchdetect_corr(x,n,lag+1),d=a-2*b+c;double p=fabs(d)>1e-12?.5*(a-c)/d:0;return rate/(lag+p);
}
#ifdef __cplusplus
}
#endif
#endif
