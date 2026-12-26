/* SPDX-License-Identifier: MIT
 * @file mulib-audio-take.h
 * Bounded recording take registry and selected take.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_TAKE_H
#define MULIB_AUDIO_TAKE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t id,start,frames;unsigned channels;}mulib_audio_take_item;
typedef struct{mulib_audio_take_item *items;size_t count,capacity,selected;}mulib_audio_take;
static inline bool mulib_audio_take_add(mulib_audio_take *t,mulib_audio_take_item item){if(t->count>=t->capacity||!item.channels||item.frames>UINT64_MAX-item.start)return false;for(size_t i=0;i<t->count;i++)if(t->items[i].id==item.id)return false;t->items[t->count]=item;t->selected=t->count++;return true;}
static inline bool mulib_audio_take_select(mulib_audio_take *t,uint64_t id){for(size_t i=0;i<t->count;i++)if(t->items[i].id==id){t->selected=i;return true;}return false;}
#ifdef __cplusplus
}
#endif
#endif
