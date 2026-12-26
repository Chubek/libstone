/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-chaos.h
 * Logistic and Hénon chaotic maps.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_CHAOS_H
#define MULIB_DSP_CHAOS_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline double mulib_dsp_chaos_logistic(double *x,double r){*x=r*(*x)*(1-*x);return 2*(*x)-1;}
typedef struct{double x,y;}mulib_dsp_chaos_henon;
static inline double mulib_dsp_chaos_henon_tick(mulib_dsp_chaos_henon *s,double a,double b){double x=1-a*s->x*s->x+s->y;s->y=b*s->x;s->x=x;return x;}
#ifdef __cplusplus
}
#endif
#endif
