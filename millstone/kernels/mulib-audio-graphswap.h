/* SPDX-License-Identifier: MIT
 * @file mulib-audio-graphswap.h
 * Single producer/single render thread ownership exchange with deferred reclamation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_GRAPHSWAP_H
#define MULIB_AUDIO_GRAPHSWAP_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{void *pending,*retired,*active;}mulib_audio_graphswap;
/* Only control thread publishes and collects; only audio thread commits.
 * A pending plan can be accepted only if there is no unpublished retirement. */
static inline bool mulib_audio_graphswap_publish(mulib_audio_graphswap *s,void *plan){if(!plan||!__atomic_always_lock_free(sizeof(void*),0))return false;void *nil=NULL;return __atomic_compare_exchange_n(&s->pending,&nil,plan,false,__ATOMIC_RELEASE,__ATOMIC_RELAXED);}
static inline void *mulib_audio_graphswap_commit(mulib_audio_graphswap *s){if(__atomic_load_n(&s->retired,__ATOMIC_ACQUIRE))return s->active;void *p=__atomic_exchange_n(&s->pending,NULL,__ATOMIC_ACQ_REL);if(p){void *old=s->active;s->active=p;__atomic_store_n(&s->retired,old,__ATOMIC_RELEASE);}return s->active;}
static inline void *mulib_audio_graphswap_collect(mulib_audio_graphswap *s){return __atomic_exchange_n(&s->retired,NULL,__ATOMIC_ACQ_REL);}
#ifdef __cplusplus
}
#endif
#endif
