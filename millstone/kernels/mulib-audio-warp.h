/* SPDX-License-Identifier: MIT
 * @file mulib-audio-warp.h
 * Strictly increasing timeline warp markers and fractional source mapping.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_WARP_H
#define MULIB_AUDIO_WARP_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t frame;double source;}mulib_audio_warp_marker;
static inline bool mulib_audio_warp(const mulib_audio_warp_marker *m,size_t n,uint64_t frame,double *out){
    if(!n||frame<m[0].frame||frame>m[n-1].frame)return false;
    for(size_t i=0;i<n;i++)if(!isfinite(m[i].source)||(i&&m[i].frame<=m[i-1].frame))return false;
    size_t i=0;while(i+1<n&&frame>m[i+1].frame)++i;*out=i+1==n?m[i].source:m[i].source+(m[i+1].source-m[i].source)*(double)(frame-m[i].frame)/(double)(m[i+1].frame-m[i].frame);return true;
}
#ifdef __cplusplus
}
#endif
#endif
