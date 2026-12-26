/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-comb.h
 * Feedforward or feedback integer-delay comb filters.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_COMB_H
#define MULIB_DSP_COMB_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{float *ring;size_t n,cursor;float gain;bool feedback;}mulib_dsp_comb;
static inline float mulib_dsp_comb_tick(mulib_dsp_comb *s,float x){float y=x+s->gain*s->ring[s->cursor];s->ring[s->cursor]=s->feedback?y:x;s->cursor=(s->cursor+1)%s->n;return y;}
#ifdef __cplusplus
}
#endif
#endif
