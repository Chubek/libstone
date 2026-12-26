/* SPDX-License-Identifier: MIT
 * @file mulib-audio-pool.h
 * Fixed-size caller-backed buffer leases, exclusive owner.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_POOL_H
#define MULIB_AUDIO_POOL_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{float *data;unsigned char *used;size_t count,samples;}mulib_audio_pool;
static inline bool mulib_audio_pool_init(mulib_audio_pool *p,float *data,unsigned char *used,size_t count,size_t samples){
    if(!p||!data||!used||!samples||!count||count>SIZE_MAX/sizeof(float)/samples)return false;
    p->data=data;p->used=used;p->count=count;p->samples=samples;memset(used,0,count);return true;
}
static inline float *mulib_audio_pool_acquire(mulib_audio_pool *p,size_t *id){
    for(size_t i=0;i<p->count;i++)if(!p->used[i]){p->used[i]=1;*id=i;return p->data+i*p->samples;}
    return NULL;
}
static inline bool mulib_audio_pool_release(mulib_audio_pool *p,size_t id){
    if(id>=p->count||!p->used[id])return false;
    p->used[id]=0;return true;
}
#ifdef __cplusplus
}
#endif
#endif
