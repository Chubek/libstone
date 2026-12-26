/* SPDX-License-Identifier: MIT
 * @file mulib-music-interval.h
 * Signed semitone arithmetic, inverted pitch classes and ratio conversion.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSIC_INTERVAL_H
#define MULIB_MUSIC_INTERVAL_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline int64_t mulib_music_interval_distance(int from,int to){return (int64_t)to-from;}
static inline int mulib_music_interval_class(int interval){int i=(interval%12+12)%12;return i>6?12-i:i;}
static inline double mulib_music_interval_ratio(double semitones){return exp2(semitones/12);}
#ifdef __cplusplus
}
#endif
#endif
