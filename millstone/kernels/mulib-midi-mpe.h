/* SPDX-License-Identifier: MIT
 * @file mulib-midi-mpe.h
 * Per-member-channel MPE expression state for pitch bend, pressure, and CC74.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MIDI_MPE_H
#define MULIB_MIDI_MPE_H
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
typedef struct{double bend,pressure,timbre;uint8_t note;bool active;}mulib_midi_mpe_channel;
typedef struct{mulib_midi_mpe_channel channel[16];unsigned first,last;double bend_range;}mulib_midi_mpe;
static inline bool mulib_midi_mpe_feed(mulib_midi_mpe *s,mulib_midi_message m){
    unsigned c=m.status&15u,k=m.status&0xf0;if(c<s->first||c>s->last||!mulib_midi_message_valid(m))return false;
    mulib_midi_mpe_channel *v=s->channel+c;
    if(k==0x90&&m.data2){v->note=m.data1;v->active=true;}
    else if(mulib_midi_message_note_off(m)){if(v->note==m.data1)v->active=false;}
    else if(k==0xe0)v->bend=((m.data1+128.0*m.data2)-8192)/8192*s->bend_range;
    else if(k==0xd0)v->pressure=m.data1/127.0;
    else if(k==0xb0&&m.data1==74)v->timbre=m.data2/127.0;
    else return false;
    return true;
}
#ifdef __cplusplus
}
#endif
#endif
