/* SPDX-License-Identifier: MIT
 * @file mulib-audio-transient.h
 * Energy-ratio onset detector with attack refractory period.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_TRANSIENT_H
#define MULIB_AUDIO_TRANSIENT_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{double fast,slow,fast_coeff,slow_coeff,threshold;size_t cooldown,refractory;}mulib_audio_transient;
static inline bool mulib_audio_transient_tick(mulib_audio_transient *s,double x){double e=x*x;s->fast=e+s->fast_coeff*(s->fast-e);s->slow=e+s->slow_coeff*(s->slow-e);if(s->cooldown){--s->cooldown;return false;}if(s->fast>1e-12&&s->fast>s->threshold*fmax(s->slow,1e-12)){s->cooldown=s->refractory;return true;}return false;}
#ifdef __cplusplus
}
#endif
#endif
