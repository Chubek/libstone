/* SPDX-License-Identifier: MIT
 * @file mulib-audio-ladspa.h
 * Optional LADSPA descriptor instance, caller-provided port buffers and lifecycle.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_LADSPA_H
#define MULIB_AUDIO_LADSPA_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#ifdef MULIB_AUDIO_ENABLE_LADSPA
#include <ladspa.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
#ifdef MULIB_AUDIO_ENABLE_LADSPA
typedef struct{const LADSPA_Descriptor *descriptor;LADSPA_Handle handle;bool active;}mulib_audio_ladspa;
static inline bool mulib_audio_ladspa_create(mulib_audio_ladspa *s,const LADSPA_Descriptor *d,unsigned long sample_rate){if(!d||!d->instantiate||!d->connect_port||!d->run||!d->cleanup)return false;LADSPA_Handle h=d->instantiate(d,sample_rate);if(!h)return false;s->descriptor=d;s->handle=h;s->active=false;return true;}
static inline bool mulib_audio_ladspa_connect(mulib_audio_ladspa *s,unsigned long port,float *buffer){if(!s->handle||port>=s->descriptor->PortCount||!buffer||s->active)return false;s->descriptor->connect_port(s->handle,port,buffer);return true;}
static inline void mulib_audio_ladspa_start(mulib_audio_ladspa *s){if(!s->active){if(s->descriptor->activate)s->descriptor->activate(s->handle);s->active=true;}}
static inline void mulib_audio_ladspa_run(mulib_audio_ladspa *s,unsigned long frames){if(s->active)s->descriptor->run(s->handle,frames);}
static inline void mulib_audio_ladspa_destroy(mulib_audio_ladspa *s){if(s->handle){if(s->active&&s->descriptor->deactivate)s->descriptor->deactivate(s->handle);s->descriptor->cleanup(s->handle);s->handle=NULL;s->active=false;}}
#endif
#ifdef __cplusplus
}
#endif
#endif
