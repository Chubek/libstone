/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-polyphony.h
 * Deterministic bounded allocation, released-first/oldest/quietest/round-robin stealing.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_POLYPHONY_H
#define MULIB_MUSYNTH_POLYPHONY_H
#include "mulib-musynth-voice.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum{MULIB_POLY_OLDEST,MULIB_POLY_QUIETEST,MULIB_POLY_RELEASED,MULIB_POLY_ROUNDROBIN}mulib_musynth_poly_policy;
typedef struct{mulib_musynth_voice *voice;size_t count,next;uint64_t age;bool pedal;mulib_musynth_poly_policy policy;}mulib_musynth_polyphony;
static inline size_t mulib_musynth_polyphony_on(mulib_musynth_polyphony *p,int32_t id,float pitch,float velocity){
    if(!p->count)return SIZE_MAX;
    size_t best=p->next%p->count;
    for(size_t i=0;i<p->count;i++){size_t j=(p->next+i)%p->count;mulib_musynth_voice *v=p->voice+j,*b=p->voice+best;
        if(v->state==MULIB_VOICE_FREE){best=j;break;}
        if(p->policy==MULIB_POLY_QUIETEST?v->level<b->level:p->policy==MULIB_POLY_RELEASED?((v->state==MULIB_VOICE_RELEASED&&b->state!=MULIB_VOICE_RELEASED)||(v->state==b->state&&v->age<b->age)):p->policy==MULIB_POLY_OLDEST&&v->age<b->age)best=j;}
    mulib_musynth_voice_on(p->voice+best,id,pitch,velocity,p->age++);p->next=(best+1)%p->count;return best;
}
static inline void mulib_musynth_polyphony_off(mulib_musynth_polyphony *p,int32_t id){for(size_t i=0;i<p->count;i++)if(p->voice[i].id==id)mulib_musynth_voice_off(p->voice+i,p->pedal);}
static inline void mulib_musynth_polyphony_pedal(mulib_musynth_polyphony *p,bool on){p->pedal=on;if(!on)for(size_t i=0;i<p->count;i++)if(p->voice[i].state==MULIB_VOICE_SUSTAINED)p->voice[i].state=MULIB_VOICE_RELEASED;}
#ifdef __cplusplus
}
#endif
#endif
