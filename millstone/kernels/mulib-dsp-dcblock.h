/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-dcblock.h
 * First-order high-pass DC blocker.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_DCBLOCK_H
#define MULIB_DSP_DCBLOCK_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{double last_x,last_y,r;}mulib_dsp_dcblock;
static inline double mulib_dsp_dcblock_tick(mulib_dsp_dcblock *s,double x){double y=x-s->last_x+s->r*s->last_y;s->last_x=x;s->last_y=y;return y;}
#ifdef __cplusplus
}
#endif
#endif
