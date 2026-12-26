/* SPDX-License-Identifier: MIT
 * @file mulib-audio-ringmod.h
 * Bipolar ring modulation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_RINGMOD_H
#define MULIB_AUDIO_RINGMOD_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline float mulib_audio_ringmod(float carrier,float modulator,float wet){return carrier*((1-wet)+wet*modulator);}
#ifdef __cplusplus
}
#endif
#endif
