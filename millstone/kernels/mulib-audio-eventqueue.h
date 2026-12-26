/* SPDX-License-Identifier: MIT
 * @file mulib-audio-eventqueue.h
 * Fixed-capacity stable time-ordered event queue. Single owner.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_EVENTQUEUE_H
#define MULIB_AUDIO_EVENTQUEUE_H
#include "mulib-audio-event.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {mulib_audio_event *items;size_t count,capacity;}mulib_audio_eventqueue;
static inline bool mulib_audio_eventqueue_push(mulib_audio_eventqueue *q,mulib_audio_event e){
    if(q->count>=q->capacity)return false;
    size_t i=q->count++;while(i&&q->items[i-1].frame>e.frame){q->items[i]=q->items[i-1];--i;}q->items[i]=e;return true;
}
static inline size_t mulib_audio_eventqueue_take(mulib_audio_eventqueue *q,uint64_t end,mulib_audio_event *out,size_t cap){
    size_t n=0;while(n<q->count&&n<cap&&q->items[n].frame<end){out[n]=q->items[n];++n;}
    if(n){memmove(q->items,q->items+n,(q->count-n)*sizeof(*out));q->count-=n;}return n;
}
#ifdef __cplusplus
}
#endif
#endif
