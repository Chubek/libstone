/* SPDX-License-Identifier: MIT
 * @file mulib-midi-stream.h
 * Incremental short-message parser with running status, real-time interleaving and SysEx skipping.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MIDI_STREAM_H
#define MULIB_MIDI_STREAM_H
#include "mulib-midi-message.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint8_t running,status,data[2],used;bool sysex;}mulib_midi_stream;
static inline bool mulib_midi_stream_feed(mulib_midi_stream *s,uint8_t b,mulib_midi_message *out){
    if(b>=0xf8){if(mulib_midi_message_size(b)==1){out->status=b;out->data1=out->data2=0;out->length=1;return true;}return false;}
    if(b&128){s->used=0;s->status=b;s->running=b<0xf0?b:0;s->sysex=b==0xf0;if(mulib_midi_message_size(b)==1){out->status=b;out->data1=out->data2=0;out->length=1;s->status=0;return true;}return false;}
    if(s->sysex)return false;
    if(!s->status)s->status=s->running;
    unsigned n=mulib_midi_message_size(s->status);if(n<2){s->used=0;return false;}
    s->data[s->used++]=b;if(s->used+1u!=n)return false;
    out->status=s->status;out->data1=s->data[0];out->data2=n==3?s->data[1]:0;out->length=(uint8_t)n;s->status=s->running;s->used=0;return true;
}
#ifdef __cplusplus
}
#endif
#endif
