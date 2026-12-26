/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-polyblep.h
 * Polynomial band-limited step correction for positive phase increment < .5.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_POLYBLEP_H
#define MULIB_DSP_POLYBLEP_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline double mulib_dsp_polyblep(double p,double dt){
    if(!(dt>0&&dt<.5))return 0;
    if(p<dt){double x=p/dt;return x+x-x*x-1;}
    if(p>1-dt){double x=(p-1)/dt;return x*x+x+x+1;}return 0;
}
#ifdef __cplusplus
}
#endif
#endif
