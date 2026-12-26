/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-noise.h
 * Deterministic white, filtered pink and bounded Brownian noise.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_NOISE_H
#define MULIB_DSP_NOISE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint32_t rng;double p[3],brown;}mulib_dsp_noise;
static inline double mulib_dsp_noise_white(mulib_dsp_noise *n){uint32_t x=n->rng?n->rng:1;x^=x<<13;x^=x>>17;x^=x<<5;n->rng=x;return 2.0*x/UINT32_MAX-1;}
static inline double mulib_dsp_noise_pink(mulib_dsp_noise *n){double w=mulib_dsp_noise_white(n);n->p[0]=.99765*n->p[0]+w*.099046;n->p[1]=.963*n->p[1]+w*.2965164;n->p[2]=.57*n->p[2]+w*1.0526913;return (n->p[0]+n->p[1]+n->p[2]+w*.1848)*.2;}
static inline double mulib_dsp_noise_brown(mulib_dsp_noise *n){n->brown=fmax(-1,fmin(1,.995*n->brown+.025*mulib_dsp_noise_white(n)));return n->brown;}
#ifdef __cplusplus
}
#endif
#endif
