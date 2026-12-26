/* SPDX-License-Identifier: MIT
 * @file mulib-audio-spsc.h
 * Bounded, atomic single-producer/single-consumer ring. GCC/Clang lock-free size_t atomics required.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_SPSC_H
#define MULIB_AUDIO_SPSC_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct { unsigned char *data; size_t slots, stride, read, write; } mulib_audio_spsc;
static inline bool mulib_audio_spsc_init(mulib_audio_spsc *q,void *storage,size_t slots,size_t stride){
    if(!q||!storage||slots<2||!stride||slots>SIZE_MAX/stride||!__atomic_always_lock_free(sizeof(size_t),0))return false;
    q->data=(unsigned char*)storage;q->slots=slots;q->stride=stride;
    __atomic_store_n(&q->read,0,__ATOMIC_RELAXED);__atomic_store_n(&q->write,0,__ATOMIC_RELAXED);return true;
}
static inline bool mulib_audio_spsc_push(mulib_audio_spsc *q,const void *item){
    size_t w=__atomic_load_n(&q->write,__ATOMIC_RELAXED),next=(w+1)%q->slots;
    if(next==__atomic_load_n(&q->read,__ATOMIC_ACQUIRE))return false;
    memcpy(q->data+w*q->stride,item,q->stride);__atomic_store_n(&q->write,next,__ATOMIC_RELEASE);return true;
}
static inline bool mulib_audio_spsc_pop(mulib_audio_spsc *q,void *item){
    size_t r=__atomic_load_n(&q->read,__ATOMIC_RELAXED);
    if(r==__atomic_load_n(&q->write,__ATOMIC_ACQUIRE))return false;
    memcpy(item,q->data+r*q->stride,q->stride);__atomic_store_n(&q->read,(r+1)%q->slots,__ATOMIC_RELEASE);return true;
}
#ifdef __cplusplus
}
#endif
#endif
