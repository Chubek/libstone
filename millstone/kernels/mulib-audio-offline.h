/* SPDX-License-Identifier: MIT
 * @file mulib-audio-offline.h
 * Deterministic block renderer and sink using a prepared processor.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_OFFLINE_H
#define MULIB_AUDIO_OFFLINE_H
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
typedef bool (*mulib_audio_offline_sink)(void*,const mulib_audio_process_context*);
static inline bool mulib_audio_offline_render(const mulib_audio_processor *p,void *state,mulib_audio_process_context *ctx,uint64_t total,size_t block,const mulib_audio_event *events,size_t event_count,mulib_audio_offline_sink sink,void *user){
    if(!mulib_audio_processor_valid(p)||!ctx||!block||total>UINT64_MAX-ctx->position||(!events&&event_count)||!sink)return false;
    size_t i=0;uint64_t left=total;
    while(left){size_t n=left<block?(size_t)left:block;ctx->frames=n;
        for(size_t j=0;j<ctx->output_count;j++)ctx->outputs[j].frames=n;
        if(ctx->input_count)return false; /* source processors only */
        size_t start=i;while(i<event_count&&events[i].frame<ctx->position+n)++i;
        ctx->events=events?events+start:NULL;ctx->event_count=i-start;
        if(ctx->scratch)mulib_audio_arena_reset(ctx->scratch);
        if(!mulib_audio_process_valid(ctx)||p->process(state,ctx)||!sink(user,ctx))return false;
        ctx->position+=n;left-=n;
    }return true;
}
#ifdef __cplusplus
}
#endif
#endif
