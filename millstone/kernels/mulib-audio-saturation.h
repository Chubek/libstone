/* SPDX-License-Identifier: MIT
 * @file mulib-audio-saturation.h
 * Symmetric and bias-adjusted hyperbolic tangent saturator.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_SATURATION_H
#define MULIB_AUDIO_SATURATION_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline double mulib_audio_saturation(double x,double drive,double bias){return tanh(drive*x+bias)-tanh(bias);}
#ifdef __cplusplus
}
#endif
#endif
