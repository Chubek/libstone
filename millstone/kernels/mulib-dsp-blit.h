/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-blit.h
 * Normalized band-limited impulse train via Dirichlet kernel.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_BLIT_H
#define MULIB_DSP_BLIT_H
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
static inline double mulib_dsp_blit(double phase,unsigned harmonics){
    double p=mulib_dsp_phase_wrap(phase),a=.5*MULIB_DSP_TAU*p,d=sin(a),m=2.0*harmonics+1;
    return fabs(d)<1e-12?1:sin(m*a)/(m*d);
}
#ifdef __cplusplus
}
#endif
#endif
