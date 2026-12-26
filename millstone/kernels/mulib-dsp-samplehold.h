/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-samplehold.h
 * Triggered sample-and-hold with rising-edge detection.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_SAMPLEHOLD_H
#define MULIB_DSP_SAMPLEHOLD_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{double value;bool high;}mulib_dsp_samplehold;
static inline double mulib_dsp_samplehold_tick(mulib_dsp_samplehold *s,double signal,bool trigger){if(trigger&&!s->high)s->value=signal;s->high=trigger;return s->value;}
#ifdef __cplusplus
}
#endif
#endif
