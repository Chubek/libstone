/* SPDX-License-Identifier: MIT
 * @file mulib-midi-sequencer.h
 * Scan sorted absolute-frame MIDI events for the next processing interval.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MIDI_SEQUENCER_H
#define MULIB_MIDI_SEQUENCER_H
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
typedef struct{uint64_t frame;mulib_midi_message msg;}mulib_midi_timed;
static inline size_t mulib_midi_sequencer_lower(const mulib_midi_timed *e,size_t n,uint64_t frame){size_t lo=0,hi=n;while(lo<hi){size_t m=lo+(hi-lo)/2;if(e[m].frame<frame)lo=m+1;else hi=m;}return lo;}
static inline size_t mulib_midi_sequencer(const mulib_midi_timed *e,size_t n,uint64_t start,size_t frames,const mulib_midi_timed **first){size_t a=mulib_midi_sequencer_lower(e,n,start),b=a;while(b<n&&e[b].frame-start<frames)++b;*first=e?e+a:NULL;return b-a;}
#ifdef __cplusplus
}
#endif
#endif
