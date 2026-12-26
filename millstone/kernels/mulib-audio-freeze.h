/* SPDX-License-Identifier: MIT
 * @file mulib-audio-freeze.h
 * Caller-backed frozen PCM cache keyed by track revision and render format.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_FREEZE_H
#define MULIB_AUDIO_FREEZE_H
#include "mulib-audio-block.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t revision;double rate;size_t channels,frames;float *samples;bool valid;}mulib_audio_freeze;
static inline bool mulib_audio_freeze_matches(const mulib_audio_freeze *s,uint64_t revision,double rate,size_t channels){return s->valid&&s->revision==revision&&s->rate==rate&&s->channels==channels;}
static inline void mulib_audio_freeze_invalidate(mulib_audio_freeze *s){s->valid=false;}
static inline bool mulib_audio_freeze_read(const mulib_audio_freeze *s,size_t offset,mulib_audio_block b){
    if(!s->valid||offset>s->frames||b.frames>s->frames-offset||b.channels!=s->channels||!mulib_audio_block_valid(b))return false;
    for(size_t i=0;i<b.frames;i++)for(size_t c=0;c<b.channels;c++)b.planes[c][i*b.stride]=s->samples[(offset+i)*b.channels+c];
    return true;
}
#ifdef __cplusplus
}
#endif
#endif
