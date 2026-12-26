/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-voice.h
 * Voice identity, gate, release and age.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_VOICE_H
#define MULIB_MUSYNTH_VOICE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum{MULIB_VOICE_FREE,MULIB_VOICE_HELD,MULIB_VOICE_RELEASED,MULIB_VOICE_SUSTAINED}mulib_musynth_voice_state;
typedef struct{int32_t id;float pitch,velocity,level;uint64_t age;mulib_musynth_voice_state state;}mulib_musynth_voice;
static inline void mulib_musynth_voice_on(mulib_musynth_voice *v,int32_t id,float pitch,float velocity,uint64_t age){v->id=id;v->pitch=pitch;v->velocity=velocity;v->age=age;v->level=0;v->state=MULIB_VOICE_HELD;}
static inline void mulib_musynth_voice_off(mulib_musynth_voice *v,bool pedal){if(v->state==MULIB_VOICE_HELD)v->state=pedal?MULIB_VOICE_SUSTAINED:MULIB_VOICE_RELEASED;}
#ifdef __cplusplus
}
#endif
#endif
