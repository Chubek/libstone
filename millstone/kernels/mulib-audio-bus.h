/* SPDX-License-Identifier: MIT
 * @file mulib-audio-bus.h
 * Accumulate a gain-scaled multichannel block into a matching bus.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_BUS_H
#define MULIB_AUDIO_BUS_H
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
static inline bool mulib_audio_bus_add(mulib_audio_block dst,mulib_audio_block src,float gain){
    if(!mulib_audio_block_valid(dst)||!mulib_audio_block_valid(src)||dst.channels!=src.channels||dst.frames!=src.frames||!isfinite(gain))return false;
    for(size_t c=0;c<dst.channels;c++)for(size_t i=0;i<dst.frames;i++)dst.planes[c][i*dst.stride]+=src.planes[c][i*src.stride]*gain;
    return true;
}
#ifdef __cplusplus
}
#endif
#endif
