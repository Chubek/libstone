/* SPDX-License-Identifier: MIT
 * @file mulib-audio-pluginipc.h
 * Bounded shared-memory request/response transport using two SPSC channels.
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
#ifdef __cplusplus
}
#endif
#endif
