/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-slew.h
 * Asymmetric bounded slew per sample.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_SLEW_H
#define MULIB_DSP_SLEW_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{double value,rise,fall;}mulib_dsp_slew;
static inline double mulib_dsp_slew_tick(mulib_dsp_slew *s,double target){double d=target-s->value;s->value+=fmin(s->rise,fmax(-s->fall,d));return s->value;}
#ifdef __cplusplus
}
#endif
#endif
