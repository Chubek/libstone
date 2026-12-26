/* SPDX-License-Identifier: MIT
 * @file mulib-audio-record.h
 * Audio-thread recording FIFO and worker-thread draining into PCM writer.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_RECORD_H
#define MULIB_AUDIO_RECORD_H
#include "mulib-audio-stream.h"
#include "mulib-audio-writer.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{mulib_audio_stream *stream;uint64_t lost,write_lost;}mulib_audio_record;
static inline size_t mulib_audio_record_push(mulib_audio_record *r,const float *samples,size_t frames){size_t n=mulib_audio_stream_write(r->stream,samples,frames);uint64_t lost=frames-n;r->lost=lost>UINT64_MAX-r->lost?UINT64_MAX:r->lost+lost;return n;}
static inline size_t mulib_audio_record_drain(mulib_audio_record *r,mulib_audio_writer *writer,float *scratch,size_t frames){if(writer->channels!=r->stream->channels)return 0;size_t n=mulib_audio_stream_read(r->stream,scratch,frames);size_t written=mulib_audio_writer_write(writer,scratch,n);uint64_t drop=n-written;r->write_lost=drop>UINT64_MAX-r->write_lost?UINT64_MAX:r->write_lost+drop;return written;}
#ifdef __cplusplus
}
#endif
#endif
