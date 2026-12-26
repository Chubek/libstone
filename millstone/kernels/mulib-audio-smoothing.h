/* SPDX-License-Identifier: MIT
 * @file mulib-audio-smoothing.h
 * Sample-count linear parameter ramps with exact endpoint.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_SMOOTHING_H
#define MULIB_AUDIO_SMOOTHING_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{double current,target,step;size_t remaining;}mulib_audio_smoothing;
static inline void mulib_audio_smoothing_set(mulib_audio_smoothing *s,double target,size_t frames){s->target=target;s->remaining=frames;if(frames)s->step=(target-s->current)/(double)frames;else{s->current=target;s->step=0;}}
static inline double mulib_audio_smoothing_tick(mulib_audio_smoothing *s){if(s->remaining){--s->remaining;s->current=s->remaining?s->current+s->step:s->target;}return s->current;}
#ifdef __cplusplus
}
#endif
#endif
