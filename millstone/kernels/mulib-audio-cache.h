/* SPDX-License-Identifier: MIT
 * @file mulib-audio-cache.h
 * Caller-backed keyed PCM cache with pinning and LRU replacement.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_CACHE_H
#define MULIB_AUDIO_CACHE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t key,age;float *samples;size_t frames;unsigned pins;bool valid;}mulib_audio_cache_entry;
typedef struct{mulib_audio_cache_entry *entries;size_t count;uint64_t age;}mulib_audio_cache;
static inline mulib_audio_cache_entry *mulib_audio_cache_find(mulib_audio_cache *s,uint64_t key){for(size_t i=0;i<s->count;i++)if(s->entries[i].valid&&s->entries[i].key==key){s->entries[i].age=++s->age;return s->entries+i;}return NULL;}
static inline mulib_audio_cache_entry *mulib_audio_cache_replace(mulib_audio_cache *s,uint64_t key){mulib_audio_cache_entry *e=mulib_audio_cache_find(s,key);if(e)return e;for(size_t i=0;i<s->count;i++){mulib_audio_cache_entry *v=s->entries+i;if(!v->pins&&(!e||!v->valid||v->age<e->age))e=v;if(e&&!e->valid)break;}if(e){e->key=key;e->age=++s->age;e->valid=true;e->frames=0;}return e;}
#ifdef __cplusplus
}
#endif
#endif
