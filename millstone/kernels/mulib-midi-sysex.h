/* SPDX-License-Identifier: MIT
 * @file mulib-midi-sysex.h
 * Bounded SysEx parser, excludes delimiters, preserves real-time interleaving.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MIDI_SYSEX_H
#define MULIB_MIDI_SYSEX_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint8_t *data;size_t cap,count;bool active,overflow;}mulib_midi_sysex;
static inline int mulib_midi_sysex_feed(mulib_midi_sysex *s,uint8_t b){
    if(b>=0xf8)return 0;
    if(b==0xf0){s->count=0;s->overflow=false;s->active=true;return 0;}
    if(!s->active)return 0;
    if(b==0xf7){s->active=false;return s->overflow?-1:1;}
    if(b&128){s->active=false;return -1;}
    if(s->count<s->cap)s->data[s->count++]=b;else s->overflow=true;
    return 0;
}
#ifdef __cplusplus
}
#endif
#endif
