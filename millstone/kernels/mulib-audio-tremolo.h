/* SPDX-License-Identifier: MIT
 * @file mulib-audio-tremolo.h
 * Bipolar modulation of gain with normalized depth.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_TREMOLO_H
#define MULIB_AUDIO_TREMOLO_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline float mulib_audio_tremolo(float x,double lfo,double depth){return (float)(x*(1-depth*.5*(1-lfo)));}
#ifdef __cplusplus
}
#endif
#endif
