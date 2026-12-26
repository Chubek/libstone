/* SPDX-License-Identifier: MIT
 * @file mulib-midi-clock.h
 * MIDI beat clock tracking with smoothed inter-pulse period and song position.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MIDI_CLOCK_H
#define MULIB_MIDI_CLOCK_H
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
typedef struct{uint64_t last,pulses;double interval;bool running,seen;}mulib_midi_clock;
static inline void mulib_midi_clock_feed(mulib_midi_clock *s,mulib_midi_message m,uint64_t frame){
    switch(m.status){case 0xfa:s->running=true;s->pulses=0;s->seen=false;break;case 0xfb:s->running=true;break;case 0xfc:s->running=false;break;case 0xf2:s->pulses=6u*(m.data1+128u*m.data2);break;case 0xf8:if(s->seen&&frame>s->last){double d=(double)(frame-s->last);s->interval=s->interval>0?.9*s->interval+.1*d:d;}s->seen=true;s->last=frame;if(s->running&&s->pulses<UINT64_MAX)++s->pulses;break;default:break;}
}
static inline double mulib_midi_clock_bpm(const mulib_midi_clock *s,double rate){return s->interval>0?60*rate/(24*s->interval):0;}
#ifdef __cplusplus
}
#endif
#endif
