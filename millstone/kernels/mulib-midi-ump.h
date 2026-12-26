/* SPDX-License-Identifier: MIT
 * @file mulib-midi-ump.h
 * Universal MIDI Packet word framing and MIDI 1 channel-voice conversion.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MIDI_UMP_H
#define MULIB_MIDI_UMP_H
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
typedef struct{uint32_t words[4];unsigned count;}mulib_midi_ump;
static inline unsigned mulib_midi_ump_words(uint32_t first){static const unsigned n[16]={1,1,1,2,2,4,1,1,2,2,2,3,3,4,4,4};return n[first>>28];}
static inline bool mulib_midi_ump_from_midi1(mulib_midi_ump *p,unsigned group,mulib_midi_message m){
    if(group>15||m.status>=0xf0||!mulib_midi_message_valid(m))return false;
    p->words[0]=0x20000000u|(group<<24)|((uint32_t)m.status<<16)|((uint32_t)m.data1<<8)|m.data2;p->count=1;return true;
}
static inline bool mulib_midi_ump_to_midi1(const mulib_midi_ump *p,mulib_midi_message *m){if(p->count!=1||p->words[0]>>28!=2)return false;uint32_t x=p->words[0];m->status=(uint8_t)(x>>16);m->data1=(uint8_t)(x>>8);m->data2=(uint8_t)x;m->length=(uint8_t)mulib_midi_message_size(m->status);return m->status<0xf0&&mulib_midi_message_valid(*m);}
#ifdef __cplusplus
}
#endif
#endif
