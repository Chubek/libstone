/* SPDX-License-Identifier: MIT
 * @file mulib-midi-stepseq.h
 * Step-to-note pattern expansion with per-step gate and velocity.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MIDI_STEPSEQ_H
#define MULIB_MIDI_STEPSEQ_H
#include "mulib-midi-pattern.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint8_t note,velocity,channel;double gate;bool active;}mulib_midi_step;
static inline bool mulib_midi_stepseq(const mulib_midi_step *steps,size_t count,uint64_t start,uint64_t step,mulib_midi_pattern *p){
    if(!step||count>(UINT64_MAX-start)/step)return false;
    size_t needed=0;for(size_t i=0;i<count;i++)if(steps[i].active){if(!(steps[i].gate>0&&steps[i].gate<=1)||steps[i].note>127||steps[i].velocity>127||steps[i].channel>15)return false;++needed;}if(needed>p->cap-p->count)return false;
    for(size_t i=0;i<count;i++)if(steps[i].active){mulib_midi_pattern_note n={start+i*step,(uint64_t)fmax(1,floor((double)step*steps[i].gate)),steps[i].note,steps[i].velocity,steps[i].channel};if(!mulib_midi_pattern_insert(p,n))return false;}
    return true;
}
#ifdef __cplusplus
}
#endif
#endif
