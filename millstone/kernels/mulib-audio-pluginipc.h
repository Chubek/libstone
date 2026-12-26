/* SPDX-License-Identifier: MIT
 * @file mulib-audio-pluginipc.h
 * Bounded request/response queues and relocatable shared-memory SPSC channels.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PLUGINIPC_H
#define MULIB_AUDIO_PLUGINIPC_H
#include "mulib-audio-spsc.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t serial;uint32_t command,bytes;unsigned char payload[240];}mulib_audio_pluginipc_message;
typedef struct{mulib_audio_spsc requests,replies;}mulib_audio_pluginipc;
static inline bool mulib_audio_pluginipc_send(mulib_audio_spsc *q,const mulib_audio_pluginipc_message *m){return q->stride==sizeof(*m)&&m->bytes<=sizeof(m->payload)&&mulib_audio_spsc_push(q,m);}
static inline bool mulib_audio_pluginipc_recv(mulib_audio_spsc *q,mulib_audio_pluginipc_message *m){return q->stride==sizeof(*m)&&mulib_audio_spsc_pop(q,m)&&m->bytes<=sizeof(m->payload);}
/* Relocatable message channel for shared mappings. Header and slots occupy one
 * allocation/mmap. Each process may map it at a different virtual address.
 * Initialize once before sharing. API is SPSC and does not wait or signal. */
typedef struct{size_t capacity,read,write;}mulib_audio_pluginipc_shared;
static inline size_t mulib_audio_pluginipc_shared_size(size_t slots){
    return slots>=2&&slots<=(SIZE_MAX-sizeof(mulib_audio_pluginipc_shared))/sizeof(mulib_audio_pluginipc_message)?sizeof(mulib_audio_pluginipc_shared)+slots*sizeof(mulib_audio_pluginipc_message):0;
}
static inline bool mulib_audio_pluginipc_shared_init(mulib_audio_pluginipc_shared *s,size_t bytes,size_t slots){
    size_t need=mulib_audio_pluginipc_shared_size(slots);
    if(!s||!need||bytes<need||!__atomic_always_lock_free(sizeof(size_t),0))return false;
    s->capacity=slots;__atomic_store_n(&s->read,0,__ATOMIC_RELAXED);__atomic_store_n(&s->write,0,__ATOMIC_RELAXED);return true;
}
static inline bool mulib_audio_pluginipc_shared_send(mulib_audio_pluginipc_shared *s,const mulib_audio_pluginipc_message *m){
    if(m->bytes>sizeof(m->payload))return false;
    size_t w=__atomic_load_n(&s->write,__ATOMIC_RELAXED),next=(w+1)%s->capacity;
    if(next==__atomic_load_n(&s->read,__ATOMIC_ACQUIRE))return false;
    unsigned char *data=(unsigned char*)(s+1);memcpy(data+w*sizeof(*m),m,sizeof(*m));__atomic_store_n(&s->write,next,__ATOMIC_RELEASE);return true;
}
static inline bool mulib_audio_pluginipc_shared_recv(mulib_audio_pluginipc_shared *s,mulib_audio_pluginipc_message *m){
    size_t r=__atomic_load_n(&s->read,__ATOMIC_RELAXED);
    if(r==__atomic_load_n(&s->write,__ATOMIC_ACQUIRE))return false;
    const unsigned char *data=(const unsigned char*)(s+1);memcpy(m,data+r*sizeof(*m),sizeof(*m));__atomic_store_n(&s->read,(r+1)%s->capacity,__ATOMIC_RELEASE);return m->bytes<=sizeof(m->payload);
}
#ifdef __cplusplus
}
#endif
#endif
