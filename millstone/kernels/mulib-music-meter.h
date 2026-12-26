/* SPDX-License-Identifier: MIT
 * @file mulib-music-meter.h
 * Convert ticks to bar, beat and sub-beat for a constant meter.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSIC_METER_H
#define MULIB_MUSIC_METER_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t bar,beat,tick;}mulib_music_meter_position;
static inline bool mulib_music_meter(uint64_t tick,unsigned ppq,unsigned numerator,unsigned denominator,mulib_music_meter_position *out){
    if(!numerator||!denominator||((uint64_t)ppq*4)%denominator)return false;
    uint64_t beat=(uint64_t)ppq*4/denominator;if(!beat||beat>UINT64_MAX/numerator)return false;
    out->bar=tick/(beat*numerator);out->beat=(tick/beat)%numerator;out->tick=tick%beat;return true;
}
#ifdef __cplusplus
}
#endif
#endif
