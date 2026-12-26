/* SPDX-License-Identifier: MIT
 * @file mulib-midi-message.h
 * Fixed-size MIDI 1.0 short messages and channel voice validation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MIDI_MESSAGE_H
#define MULIB_MIDI_MESSAGE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint8_t status,data1,data2,length;}mulib_midi_message;
static inline unsigned mulib_midi_message_size(uint8_t status){
    if(status<0x80)return 0;
    if(status<0xf0)return (status&0xe0)==0xc0?2:3;
    switch(status){case 0xf1:case 0xf3:return 2;case 0xf2:return 3;case 0xf6:case 0xf7:case 0xf8:case 0xfa:case 0xfb:case 0xfc:case 0xfe:case 0xff:return 1;default:return 0;}
}
static inline bool mulib_midi_message_valid(mulib_midi_message m){return m.length&&m.length==mulib_midi_message_size(m.status)&&(m.length<2||m.data1<128)&&(m.length<3||m.data2<128);}
static inline bool mulib_midi_message_note_off(mulib_midi_message m){return (m.status&0xf0)==0x80||((m.status&0xf0)==0x90&&m.data2==0);}
#ifdef __cplusplus
}
#endif
#endif
