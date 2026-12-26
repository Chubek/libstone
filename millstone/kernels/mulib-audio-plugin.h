/* SPDX-License-Identifier: MIT
 * @file mulib-audio-plugin.h
 * Native plugin descriptor, lifecycle and processor ABI.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PLUGIN_H
#define MULIB_AUDIO_PLUGIN_H
#include "mulib-audio-process.h"
#include "mulib-audio-param.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_AUDIO_PLUGIN_ABI 1u
typedef struct{uint32_t abi,size;const char *id,*name,*vendor;void *(*create)(void);const mulib_audio_processor *processor;size_t parameter_count;const mulib_audio_param *parameters;}mulib_audio_plugin;
static inline bool mulib_audio_plugin_valid(const mulib_audio_plugin *p){if(!p||p->abi!=MULIB_AUDIO_PLUGIN_ABI||p->size<sizeof(*p)||!p->id||!*p->id||!p->name||!p->create||!mulib_audio_processor_valid(p->processor)||(!p->parameters&&p->parameter_count))return false;for(size_t i=0;i<p->parameter_count;i++)if(!mulib_audio_param_valid(p->parameters[i]))return false;return true;}
#ifdef __cplusplus
}
#endif
#endif
