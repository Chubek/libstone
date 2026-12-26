/* SPDX-License-Identifier: MIT
 * @file mulib-music-tuning.h
 * Arbitrary periodic tunings with reference degree and period ratio.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSIC_TUNING_H
#define MULIB_MUSIC_TUNING_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{const double *ratios;size_t count;double period,reference_hz;int reference_note;}mulib_music_tuning;
static inline double mulib_music_tuning_hz(const mulib_music_tuning *s,int note){
    if(!s||!s->ratios||!s->count||s->count>INT_MAX||s->reference_hz<=0||s->period<=0)return NAN;
    int64_t d=(int64_t)note-s->reference_note,n=(int64_t)s->count,q=d/n,r=d%n;if(r<0){r+=n;--q;}return s->reference_hz*pow(s->period,(double)q)*s->ratios[r];
}
#ifdef __cplusplus
}
#endif
#endif
