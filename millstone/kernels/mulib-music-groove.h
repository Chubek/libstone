/* SPDX-License-Identifier: MIT
 * @file mulib-music-groove.h
 * Swing and groove templates applied to normalized grid positions.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSIC_GROOVE_H
#define MULIB_MUSIC_GROOVE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline double mulib_music_groove_swing(uint64_t index,double grid,double swing){return grid*((double)index+((index&1)?fmax(-.99,fmin(.99,swing)):0));}
static inline double mulib_music_groove_template(uint64_t index,double grid,const double *offset,size_t n,double amount){return grid*((double)index+(n?offset[index%n]*amount:0));}
#ifdef __cplusplus
}
#endif
#endif
