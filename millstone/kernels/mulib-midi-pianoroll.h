/* SPDX-License-Identifier: MIT
 * @file mulib-midi-pianoroll.h
 * Note hit testing, transposition and grid snapping on a MIDI pattern.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MIDI_PIANOROLL_H
#define MULIB_MIDI_PIANOROLL_H
#include "mulib-midi-pattern.h"
#include "mulib-music-grid.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline size_t mulib_midi_pianoroll_hit(const mulib_midi_pattern *p,uint64_t tick,unsigned note){for(size_t i=p->count;i;i--){const mulib_midi_pattern_note *n=p->notes+i-1;if(n->note==note&&tick>=n->start&&tick-n->start<n->duration)return i-1;}return SIZE_MAX;}
static inline bool mulib_midi_pianoroll_transpose(mulib_midi_pattern *p,int delta){for(size_t i=0;i<p->count;i++){int64_t n=(int64_t)p->notes[i].note+delta;if(n<0||n>127)return false;}for(size_t i=0;i<p->count;i++)p->notes[i].note=(uint8_t)(p->notes[i].note+delta);return true;}
#ifdef __cplusplus
}
#endif
#endif
