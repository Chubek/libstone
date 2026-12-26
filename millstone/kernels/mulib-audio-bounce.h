/* SPDX-License-Identifier: MIT
 * @file mulib-audio-bounce.h
 * Offline processor output capture into caller-backed interleaved PCM.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_BOUNCE_H
#define MULIB_AUDIO_BOUNCE_H
#include "mulib-audio-offline.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{float *samples;size_t channels,capacity,written,bus;}mulib_audio_bounce;
static inline bool mulib_audio_bounce_sink(void *user,const mulib_audio_process_context *c){
    mulib_audio_bounce *s=(mulib_audio_bounce*)user;if(s->bus>=c->output_count||s->written>s->capacity||c->frames>s->capacity-s->written)return false;mulib_audio_block b=c->outputs[s->bus];if(b.channels!=s->channels)return false;
    for(size_t i=0;i<b.frames;i++)for(size_t j=0;j<b.channels;j++)s->samples[(s->written+i)*s->channels+j]=b.planes[j][i*b.stride];
    s->written+=b.frames;return true;
}
#ifdef __cplusplus
}
#endif
#endif
