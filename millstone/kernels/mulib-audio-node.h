/* SPDX-License-Identifier: MIT
 * @file mulib-audio-node.h
 * Processor node descriptor and typed audio/event ports.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_NODE_H
#define MULIB_AUDIO_NODE_H
#include "mulib-audio-process.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum{MULIB_AUDIO_PORT_SIGNAL,MULIB_AUDIO_PORT_EVENTS,MULIB_AUDIO_PORT_CONTROL}mulib_audio_port_kind;
typedef struct{mulib_audio_port_kind kind;size_t channels;bool output;}mulib_audio_port;
typedef struct{uint32_t id;const mulib_audio_processor *processor;void *state;const mulib_audio_port *ports;size_t port_count;size_t latency;}mulib_audio_node;
static inline bool mulib_audio_node_port_compatible(const mulib_audio_port *a,const mulib_audio_port *b){return a->output&&!b->output&&a->kind==b->kind&&a->channels==b->channels;}
#ifdef __cplusplus
}
#endif
#endif
