/* SPDX-License-Identifier: MIT
 * @file mulib-audio-autowrite.h
 * Read/touch/latch/write automation mode state and bounded point recording.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_AUTOWRITE_H
#define MULIB_AUDIO_AUTOWRITE_H
#include "mulib-audio-automation.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum{MULIB_AUTOREAD,MULIB_AUTOTOUCH,MULIB_AUTOLATCH,MULIB_AUTOWRITE}mulib_audio_autowrite_mode;
typedef struct{mulib_audio_autowrite_mode mode;bool touched,latched;double value;}mulib_audio_autowrite;
static inline void mulib_audio_autowrite_touch(mulib_audio_autowrite *s,bool touched,double value){s->touched=touched;if(touched){s->latched=true;s->value=value;}}
static inline void mulib_audio_autowrite_stop(mulib_audio_autowrite *s){s->latched=false;s->touched=false;}
static inline bool mulib_audio_autowrite_tick(mulib_audio_autowrite *s,mulib_audio_automation *a,uint64_t frame,double *value){
    bool write=s->mode==MULIB_AUTOWRITE||(s->mode==MULIB_AUTOTOUCH&&s->touched)||(s->mode==MULIB_AUTOLATCH&&s->latched);
    if(write){mulib_audio_automation_point p={frame,s->value,MULIB_AUDIO_CURVE_LINEAR};*value=s->value;return mulib_audio_automation_set(a,p);}*value=mulib_audio_automation_at(a,frame,s->value);return true;
}
#ifdef __cplusplus
}
#endif
#endif
