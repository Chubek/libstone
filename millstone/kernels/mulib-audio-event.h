/* SPDX-License-Identifier: MIT
 * @file mulib-audio-event.h
 * Absolute sample event with note, MIDI or parameter payload.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_EVENT_H
#define MULIB_AUDIO_EVENT_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum {MULIB_AUDIO_NOTE_ON,MULIB_AUDIO_NOTE_OFF,MULIB_AUDIO_PARAMETER,MULIB_AUDIO_MIDI,MULIB_AUDIO_PANIC}mulib_audio_event_kind;
typedef struct {uint64_t frame;uint32_t target;mulib_audio_event_kind kind;union{double parameter;struct{uint8_t status,data1,data2;}midi;struct{int32_t id;float pitch,velocity;}note;}value;}mulib_audio_event;
static inline bool mulib_audio_event_offset(const mulib_audio_event *e,uint64_t start,size_t frames,size_t *offset){
    if(e->frame<start||e->frame-start>=frames)return false;
    *offset=(size_t)(e->frame-start);return true;
}
#ifdef __cplusplus
}
#endif
#endif
