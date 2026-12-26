/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-notestack.h
 * Bounded held-note stack and last/lowest/highest priority.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_NOTESTACK_H
#define MULIB_MUSYNTH_NOTESTACK_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{int32_t id;float pitch,velocity;}mulib_musynth_held_note;
typedef struct{mulib_musynth_held_note *notes;size_t count,cap;}mulib_musynth_notestack;
static inline bool mulib_musynth_notestack_on(mulib_musynth_notestack *s,mulib_musynth_held_note n){if(s->count==s->cap)return false;s->notes[s->count++]=n;return true;}
static inline bool mulib_musynth_notestack_off(mulib_musynth_notestack *s,int32_t id){for(size_t i=s->count;i>0;i--)if(s->notes[i-1].id==id){memmove(s->notes+i-1,s->notes+i,(s->count-i)*sizeof(*s->notes));--s->count;return true;}return false;}
static inline const mulib_musynth_held_note *mulib_musynth_notestack_pick(const mulib_musynth_notestack *s,int priority){if(!s->count)return NULL;size_t best=s->count-1;if(priority)for(size_t i=0;i<s->count;i++)if(priority>0?s->notes[i].pitch>s->notes[best].pitch:s->notes[i].pitch<s->notes[best].pitch)best=i;return s->notes+best;}
#ifdef __cplusplus
}
#endif
#endif
