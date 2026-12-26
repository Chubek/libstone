/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-mseg.h
 * Caller-defined multi-segment envelope, adjustable curve and optional sustain segment.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_MSEG_H
#define MULIB_DSP_MSEG_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{size_t frames;double target,curve;}mulib_dsp_mseg_segment;
typedef struct{const mulib_dsp_mseg_segment *segments;size_t count,index,elapsed,sustain;double from,value;bool gate;}mulib_dsp_mseg;
static inline double mulib_dsp_mseg_tick(mulib_dsp_mseg *e){
    while(e->index<e->count){
        const mulib_dsp_mseg_segment *s=e->segments+e->index;
        if(e->elapsed>=s->frames){e->value=s->target;if(e->gate&&e->index==e->sustain)return e->value;e->from=e->value;e->elapsed=0;++e->index;continue;}
        double t=(double)++e->elapsed/s->frames;e->value=e->from+(s->target-e->from)*pow(t,s->curve>0?s->curve:1);return e->value;
    }return e->value;
}
#ifdef __cplusplus
}
#endif
#endif
