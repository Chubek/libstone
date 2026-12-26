/* SPDX-License-Identifier: MIT
 * @file mulib-audio-arena.h
 * Aligned, bounded scratch allocations with block reset.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_ARENA_H
#define MULIB_AUDIO_ARENA_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {unsigned char *data;size_t cap,used;} mulib_audio_arena;
static inline void mulib_audio_arena_reset(mulib_audio_arena *a){a->used=0;}
static inline void *mulib_audio_arena_take(mulib_audio_arena *a,size_t bytes,size_t alignment){
    if(!a||!a->data||!alignment||(alignment&(alignment-1))||a->used>a->cap)return NULL;
    size_t pad=(size_t)(-(uintptr_t)(a->data+a->used))&(alignment-1);
    if(pad>a->cap-a->used||bytes>a->cap-a->used-pad)return NULL;
    a->used+=pad;void *p=a->data+a->used;a->used+=bytes;return p;
}
#ifdef __cplusplus
}
#endif
#endif
