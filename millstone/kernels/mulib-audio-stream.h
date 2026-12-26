/* SPDX-License-Identifier: MIT
 * @file mulib-audio-stream.h
 * SPSC PCM frame FIFO transferring whole interleaved frames.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_STREAM_H
#define MULIB_AUDIO_STREAM_H
#include "mulib-audio-spsc.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{mulib_audio_spsc ring;size_t channels;}mulib_audio_stream;
static inline bool mulib_audio_stream_init(mulib_audio_stream *s,float *storage,size_t slots,size_t channels){if(!channels||channels>SIZE_MAX/sizeof(float))return false;s->channels=channels;return mulib_audio_spsc_init(&s->ring,storage,slots,channels*sizeof(float));}
static inline size_t mulib_audio_stream_write(mulib_audio_stream *s,const float *p,size_t n){size_t i=0;while(i<n&&mulib_audio_spsc_push(&s->ring,p+i*s->channels))++i;return i;}
static inline size_t mulib_audio_stream_read(mulib_audio_stream *s,float *p,size_t n){size_t i=0;while(i<n&&mulib_audio_spsc_pop(&s->ring,p+i*s->channels))++i;return i;}
#ifdef __cplusplus
}
#endif
#endif
