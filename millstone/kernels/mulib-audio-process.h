/* SPDX-License-Identifier: MIT
 * @file mulib-audio-process.h
 * Versioned callback contract. Prepare/reset/destroy on control thread; process on exclusive render thread.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PROCESS_H
#define MULIB_AUDIO_PROCESS_H
#include "mulib-audio-block.h"
#include "mulib-audio-event.h"
#include "mulib-audio-arena.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_AUDIO_PROCESS_ABI 1u
typedef struct {uint64_t position;double sample_rate;size_t frames;const mulib_audio_block *inputs;size_t input_count;mulib_audio_block *outputs;size_t output_count;const mulib_audio_event *events;size_t event_count;mulib_audio_arena *scratch;}mulib_audio_process_context;
typedef struct {uint32_t abi,size;int(*prepare)(void*,double,size_t);void(*reset)(void*);int(*process)(void*,const mulib_audio_process_context*);size_t(*latency)(const void*);void(*destroy)(void*);}mulib_audio_processor;
static inline bool mulib_audio_processor_valid(const mulib_audio_processor *p){return p&&p->abi==MULIB_AUDIO_PROCESS_ABI&&p->size>=sizeof(*p)&&p->process;}
static inline bool mulib_audio_process_valid(const mulib_audio_process_context *c){
    if(!c||!isfinite(c->sample_rate)||c->sample_rate<=0||c->frames>UINT64_MAX-c->position||(!c->inputs&&c->input_count)||(!c->outputs&&c->output_count)||(!c->events&&c->event_count))return false;
    for(size_t i=0;i<c->input_count;i++)if(!mulib_audio_block_valid(c->inputs[i])||c->inputs[i].frames!=c->frames)return false;
    for(size_t i=0;i<c->output_count;i++)if(!mulib_audio_block_valid(c->outputs[i])||c->outputs[i].frames!=c->frames)return false;
    for(size_t i=0;i<c->event_count;i++)if(c->events[i].frame<c->position||c->events[i].frame-c->position>=c->frames||(i&&c->events[i].frame<c->events[i-1].frame))return false;
    return true;
}
#ifdef __cplusplus
}
#endif
#endif
