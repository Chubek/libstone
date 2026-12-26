/* SPDX-License-Identifier: MIT
 * @file mulib-audio-route.h
 * Apply explicit gain and channel mapping for sends and sidechain buses.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_ROUTE_H
#define MULIB_AUDIO_ROUTE_H
#include "mulib-audio-block.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{size_t from,to;float gain;}mulib_audio_route;
static inline bool mulib_audio_route_mix(mulib_audio_block dst,mulib_audio_block src,const mulib_audio_route *route,size_t n){
    if(!mulib_audio_block_valid(src)||!mulib_audio_block_valid(dst)||src.frames!=dst.frames)return false;
    for(size_t i=0;i<n;i++)if(route[i].from>=src.channels||route[i].to>=dst.channels||!isfinite(route[i].gain))return false;
    for(size_t i=0;i<n;i++)for(size_t j=0;j<src.frames;j++)dst.planes[route[i].to][j*dst.stride]+=route[i].gain*src.planes[route[i].from][j*src.stride];
    return true;
}
#ifdef __cplusplus
}
#endif
#endif
