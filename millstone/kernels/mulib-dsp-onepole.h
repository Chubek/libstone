/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-onepole.h
 * Single-pole low-pass/high-pass state.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_ONEPOLE_H
#define MULIB_DSP_ONEPOLE_H
#include "mulib-dsp-phase.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{double value,a;}mulib_dsp_onepole;
static inline bool mulib_dsp_onepole_set(mulib_dsp_onepole *s,double rate,double hz){if(rate<=0||hz<=0||hz>=rate/2||!isfinite(rate)||!isfinite(hz))return false;s->a=exp(-MULIB_DSP_TAU*hz/rate);return true;}
static inline double mulib_dsp_onepole_low(mulib_dsp_onepole *s,double x){s->value=x+s->a*(s->value-x);return s->value;}
static inline double mulib_dsp_onepole_high(mulib_dsp_onepole *s,double x){return x-mulib_dsp_onepole_low(s,x);}
#ifdef __cplusplus
}
#endif
#endif
