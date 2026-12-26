/* SPDX-License-Identifier: MIT
 * @file mulib-audio-pluginparam.h
 * Plugin parameter lookup by stable ID and normalized conversion.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PLUGINPARAM_H
#define MULIB_AUDIO_PLUGINPARAM_H
#include "mulib-audio-plugin.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline const mulib_audio_param *mulib_audio_pluginparam_find(const mulib_audio_plugin *p,uint32_t id){for(size_t i=0;i<p->parameter_count;i++)if(p->parameters[i].id==id)return p->parameters+i;return NULL;}
static inline bool mulib_audio_pluginparam_value(const mulib_audio_plugin *p,uint32_t id,double normalized,double *value){const mulib_audio_param *a=mulib_audio_pluginparam_find(p,id);if(!a||!isfinite(normalized)||!mulib_audio_param_valid(*a))return false;*value=mulib_audio_param_value(*a,normalized);return true;}
#ifdef __cplusplus
}
#endif
#endif
