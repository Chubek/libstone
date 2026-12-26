/* SPDX-License-Identifier: MIT
 * @file mulib-audio-limiter.h
 * Lookahead peak limiter using preallocated delay, immediate gain reduction and smooth release.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_LIMITER_H
#define MULIB_AUDIO_LIMITER_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{float *delay;size_t count,cursor;double ceiling,gain,release;}mulib_audio_limiter;
static inline float mulib_audio_limiter_tick(mulib_audio_limiter *s,float x){
    if(!s->count)return (float)fmax(-s->ceiling,fmin(s->ceiling,x));
    float delayed=s->delay[s->cursor];s->delay[s->cursor]=x;s->cursor=(s->cursor+1)%s->count;double peak=fabs(delayed);for(size_t i=0;i<s->count;i++)peak=fmax(peak,fabs(s->delay[i]));double target=peak>s->ceiling?s->ceiling/peak:1;s->gain=target<s->gain?target:target+s->release*(s->gain-target);return (float)(delayed*s->gain);
}
#ifdef __cplusplus
}
#endif
#endif
