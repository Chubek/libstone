/* SPDX-License-Identifier: MIT
 * @file mulib-audio-transport.h
 * Sample-clock transport with loop-aware contiguous spans.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_TRANSPORT_H
#define MULIB_AUDIO_TRANSPORT_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t position,loop_start,loop_end;bool playing,loop;}mulib_audio_transport;
static inline size_t mulib_audio_transport_span(mulib_audio_transport *s,size_t requested){
    if(!s->playing)return 0;
    if(s->loop&&s->loop_end>s->loop_start){if(s->position>=s->loop_end)s->position=s->loop_start;uint64_t n=s->loop_end-s->position;if(n<requested)return (size_t)n;}
    return requested>UINT64_MAX-s->position?(size_t)(UINT64_MAX-s->position):requested;
}
static inline bool mulib_audio_transport_advance(mulib_audio_transport *s,size_t n){if(n>mulib_audio_transport_span(s,n))return false;s->position+=n;if(s->loop&&s->loop_end>s->loop_start&&s->position==s->loop_end)s->position=s->loop_start;return true;}
#ifdef __cplusplus
}
#endif
#endif
