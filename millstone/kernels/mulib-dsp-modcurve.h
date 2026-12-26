/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-modcurve.h
 * Signed power, unipolar, bipolar and smoothstep modulation mapping.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_MODCURVE_H
#define MULIB_DSP_MODCURVE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline double mulib_dsp_modcurve(double x,double exponent,bool bipolar){x=fmax(bipolar?-1:0,fmin(1,x));return copysign(pow(fabs(x),exponent),x);}
static inline double mulib_dsp_modcurve_smooth(double x){x=fmax(0,fmin(1,x));return x*x*(3-2*x);}
#ifdef __cplusplus
}
#endif
#endif
