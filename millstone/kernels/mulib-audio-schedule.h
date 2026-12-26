/* SPDX-License-Identifier: MIT
 * @file mulib-audio-schedule.h
 * Execute a precompiled processor plan with per-node processing contexts.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_SCHEDULE_H
#define MULIB_AUDIO_SCHEDULE_H
#include "mulib-audio-process.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{const mulib_audio_processor *processor;void *state;mulib_audio_process_context *context;}mulib_audio_schedule_item;
static inline int mulib_audio_schedule_run(const mulib_audio_schedule_item *items,size_t count,uint64_t frame,size_t frames){
    for(size_t i=0;i<count;i++){const mulib_audio_schedule_item *s=items+i;s->context->position=frame;s->context->frames=frames;if(s->context->scratch)mulib_audio_arena_reset(s->context->scratch);if(!mulib_audio_processor_valid(s->processor))return -1;int r=s->processor->process(s->state,s->context);if(r)return r;}return 0;
}
#ifdef __cplusplus
}
#endif
#endif
