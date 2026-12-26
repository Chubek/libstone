/* SPDX-License-Identifier: MIT
 * @file mulib-midi-pattern.h
 * Editable bounded tick-based MIDI notes, stable start ordering.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MIDI_PATTERN_H
#define MULIB_MIDI_PATTERN_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t start,duration;uint8_t note,velocity,channel;}mulib_midi_pattern_note;
typedef struct{mulib_midi_pattern_note *notes;size_t count,cap;}mulib_midi_pattern;
static inline bool mulib_midi_pattern_insert(mulib_midi_pattern *p,mulib_midi_pattern_note n){if(p->count>=p->cap||!n.duration||n.duration>UINT64_MAX-n.start||n.note>127||n.velocity>127||n.channel>15)return false;size_t i=p->count++;while(i&&p->notes[i-1].start>n.start){p->notes[i]=p->notes[i-1];--i;}p->notes[i]=n;return true;}
static inline bool mulib_midi_pattern_remove(mulib_midi_pattern *p,size_t i){if(i>=p->count)return false;memmove(p->notes+i,p->notes+i+1,(--p->count-i)*sizeof(*p->notes));return true;}
#ifdef __cplusplus
}
#endif
#endif
