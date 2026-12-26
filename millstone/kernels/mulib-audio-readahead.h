/* SPDX-License-Identifier: MIT
 * @file mulib-audio-readahead.h
 * Worker-side refill from PCM reader into a stream; preserves unqueued pending frames.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_READAHEAD_H
#define MULIB_AUDIO_READAHEAD_H
#include "mulib-audio-reader.h"
#include "mulib-audio-stream.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{mulib_audio_reader *reader;mulib_audio_stream *stream;float *scratch;size_t capacity,offset,count;}mulib_audio_readahead;
static inline size_t mulib_audio_readahead_fill(mulib_audio_readahead *s){
    if(s->reader->channels!=s->stream->channels)return 0;
    if(s->offset==s->count){s->count=mulib_audio_reader_read(s->reader,s->scratch,s->capacity);s->offset=0;}
    size_t n=mulib_audio_stream_write(s->stream,s->scratch+s->offset*s->stream->channels,s->count-s->offset);s->offset+=n;return n;
}
#ifdef __cplusplus
}
#endif
#endif
