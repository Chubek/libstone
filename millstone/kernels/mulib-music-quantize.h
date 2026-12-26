/* SPDX-License-Identifier: MIT
 * @file mulib-music-quantize.h
 * Quantize to a nonempty twelve-tone pitch-class mask, lower tie wins.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSIC_QUANTIZE_H
#define MULIB_MUSIC_QUANTIZE_H
#include "mulib-music-scale.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline bool mulib_music_quantize(unsigned scale,double note,int *result){
    if(!(scale&4095)||!isfinite(note)||note<INT_MIN+12.0||note>INT_MAX-12.0)return false;
    int root=(int)floor(note),best=root;double diff=INFINITY;for(int d=-12;d<=12;d++){int k=root+d;if(mulib_music_scale_contains(scale,k)&&fabs(note-k)<diff){diff=fabs(note-k);best=k;}}*result=best;return true;
}
#ifdef __cplusplus
}
#endif
#endif
