/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-formant.h
 * Weighted bank of state-variable band-pass filters.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_FORMANT_H
#define MULIB_DSP_FORMANT_H
#include "mulib-dsp-svf.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{mulib_dsp_svf filter;double gain;}mulib_dsp_formant;
static inline double mulib_dsp_formant_tick(mulib_dsp_formant *s,size_t n,double x){double y=0;for(size_t i=0;i<n;i++)y+=mulib_dsp_svf_tick(&s[i].filter,x).band*s[i].gain;return y;}
#ifdef __cplusplus
}
#endif
#endif
