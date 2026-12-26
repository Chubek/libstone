/* SPDX-License-Identifier: MIT
 * @file mulib-audio-beatdetect.h
 * Tempo estimation from a nonnegative onset-strength series via normalized autocorrelation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_BEATDETECT_H
#define MULIB_AUDIO_BEATDETECT_H
#include "mulib-audio-pitchdetect.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline double mulib_audio_beatdetect(const float *onset,size_t n,double rate,double min_bpm,double max_bpm,double *confidence){
    if(!onset||n<3||!(min_bpm>0&&max_bpm>min_bpm&&rate>0))return 0;
    double a=ceil(60*rate/max_bpm),b=floor(60*rate/min_bpm);if(a>=n||b<1)return 0;
    size_t lo=(size_t)fmax(1,a),hi=(size_t)fmin(n-2,b),best=0;double score=0;
    for(size_t i=lo;i<=hi;i++){double q=mulib_audio_pitchdetect_corr(onset,n,i);if(q>score+.01){score=q;best=i;}}if(confidence)*confidence=score;return best?60*rate/best:0;
}
#ifdef __cplusplus
}
#endif
#endif
