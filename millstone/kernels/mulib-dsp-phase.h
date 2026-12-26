/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-phase.h
 * Persistent normalized phase and fractional advance, including negative frequencies.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_PHASE_H
#define MULIB_DSP_PHASE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_DSP_TAU 6.283185307179586476925286766559
typedef struct {double value;}mulib_dsp_phase;
static inline double mulib_dsp_phase_wrap(double p){return p-floor(p);}
static inline double mulib_dsp_phase_tick(mulib_dsp_phase *p,double increment){double v=p->value;p->value=mulib_dsp_phase_wrap(v+increment);return v;}
#ifdef __cplusplus
}
#endif
#endif
