/* SPDX-License-Identifier: MIT
 * @file mulib-music-scale.h
 * Pitch class masks, rotations and membership for twelve-tone scales.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSIC_SCALE_H
#define MULIB_MUSIC_SCALE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline unsigned mulib_music_scale_rotate(unsigned mask,int transpose){unsigned t=(unsigned)((transpose%12+12)%12),m=mask&4095u;return ((m<<t)|(m>>(12-t)))&4095u;}
static inline bool mulib_music_scale_contains(unsigned mask,int note){return (mask>>(unsigned)((note%12+12)%12))&1u;}
#define MULIB_MUSIC_MAJOR 0xAB5u
#define MULIB_MUSIC_NATURAL_MINOR 0x5ADu
#ifdef __cplusplus
}
#endif
#endif
