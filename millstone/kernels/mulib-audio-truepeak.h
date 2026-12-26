/* SPDX-License-Identifier: MIT
 * @file mulib-audio-truepeak.h
 * Offline oversampled peak estimation using windowed-sinc interpolation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_TRUEPEAK_H
#define MULIB_AUDIO_TRUEPEAK_H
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
static inline double mulib_audio_truepeak(const float *x,size_t n,unsigned oversampling,unsigned radius){
    if(!x||!n||!oversampling||!radius||n>SIZE_MAX/oversampling)return 0;
    double peak=0;for(size_t i=0;i<=(n-1)*oversampling;i++)peak=fmax(peak,fabs(mulib_dsp_sinc_at(x,n,(double)i/oversampling,radius,1)));return peak;
}
#ifdef __cplusplus
}
#endif
#endif
