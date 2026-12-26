/* SPDX-License-Identifier: MIT
 * @file mulib-music-rhythm.h
 * Exact rational beat subdivisions and Euclidean rhythm distribution.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSIC_RHYTHM_H
#define MULIB_MUSIC_RHYTHM_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline bool mulib_music_rhythm_ticks(uint64_t ppq,unsigned numerator,unsigned denominator,uint64_t *ticks){if(!denominator||(!numerator)||ppq>UINT64_MAX/numerator)return false;uint64_t t=ppq*numerator;if(t%denominator)return false;*ticks=t/denominator;return true;}
static inline bool mulib_music_rhythm_euclidean(unsigned step,unsigned pulses,unsigned steps){return steps&&pulses<=steps&&((uint64_t)(step%steps)*pulses%steps)<pulses;}
#ifdef __cplusplus
}
#endif
#endif
