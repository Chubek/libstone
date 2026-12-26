/* SPDX-License-Identifier: MIT
 * @file mulib-music-time.h
 * Integral musical ticks and frames with checked constant-tempo conversion.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSIC_TIME_H
#define MULIB_MUSIC_TIME_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline bool mulib_music_time_frames(uint64_t ticks,unsigned ppq,double bpm,double rate,uint64_t *frames){
    if(!ppq||!isfinite(bpm)||!isfinite(rate)||bpm<=0||rate<=0)return false;
    long double x=(long double)ticks*60*rate/(ppq*(long double)bpm);x=floorl(x+.5L);if(!isfinite(x)||x<0||x>=18446744073709551616.0L)return false;*frames=(uint64_t)x;return true;
}
static inline double mulib_music_time_beats(uint64_t frames,double bpm,double rate){return (double)frames*bpm/(60*rate);}
#ifdef __cplusplus
}
#endif
#endif
