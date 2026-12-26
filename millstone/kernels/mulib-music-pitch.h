/* SPDX-License-Identifier: MIT
 * @file mulib-music-pitch.h
 * MIDI semitone, frequency and cents conversion.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSIC_PITCH_H
#define MULIB_MUSIC_PITCH_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline double mulib_music_pitch_hz(double note,double a4){return a4*exp2((note-69)/12);}
static inline double mulib_music_pitch_note(double hz,double a4){return 69+12*log2(hz/a4);}
static inline double mulib_music_pitch_cents(double ratio){return 1200*log2(ratio);}
#ifdef __cplusplus
}
#endif
#endif
