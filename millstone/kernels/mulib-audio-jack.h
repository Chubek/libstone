/* SPDX-License-Identifier: MIT
 * @file mulib-audio-jack.h
 * Optional JACK full-duplex planar callback adapter with MIDI input ports supplied by caller.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_JACK_H
#define MULIB_AUDIO_JACK_H
#include "mulib-audio-process.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#ifdef MULIB_AUDIO_ENABLE_JACK
#include <jack/jack.h>
#include <jack/midiport.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
#ifdef MULIB_AUDIO_ENABLE_JACK
typedef struct{jack_client_t *client;jack_port_t **input,**output;size_t inputs,outputs;float **in_planes,**out_planes;const mulib_audio_processor *processor;void *state;uint64_t position;jack_port_t *midi;mulib_audio_event *events;size_t event_capacity;uint64_t dropped;size_t prepared_frames;double prepared_rate;}mulib_audio_jack;
static inline int mulib_audio_jack_callback(jack_nframes_t n,void *opaque){
    mulib_audio_jack *s=(mulib_audio_jack*)opaque;
    for(size_t i=0;i<s->inputs;i++)s->in_planes[i]=(float*)jack_port_get_buffer(s->input[i],n);
    for(size_t i=0;i<s->outputs;i++)s->out_planes[i]=(float*)jack_port_get_buffer(s->output[i],n);
    mulib_audio_block in={s->in_planes,s->inputs,n,1},out={s->out_planes,s->outputs,n,1};
    if(n>s->prepared_frames||(double)jack_get_sample_rate(s->client)!=s->prepared_rate){if(s->outputs)mulib_audio_block_clear(out);s->position+=n;return 0;}
    size_t count=0;if(s->midi){void *b=jack_port_get_buffer(s->midi,n);uint32_t m=jack_midi_get_event_count(b);for(uint32_t i=0;i<m;i++){jack_midi_event_t e;if(jack_midi_event_get(&e,b,i)||e.size<1||e.size>3||count>=s->event_capacity){++s->dropped;continue;}mulib_audio_event *a=s->events+count++;a->frame=s->position+e.time;a->kind=MULIB_AUDIO_MIDI;a->target=0;a->value.midi.status=e.buffer[0];a->value.midi.data1=e.size>1?e.buffer[1]:0;a->value.midi.data2=e.size>2?e.buffer[2]:0;}}
    mulib_audio_process_context c={s->position,(double)jack_get_sample_rate(s->client),n,s->inputs?&in:NULL,!!s->inputs,s->outputs?&out:NULL,!!s->outputs,s->events,count,NULL};
    int rc=s->processor->process(s->state,&c);if(rc&&s->outputs)mulib_audio_block_clear(out);s->position+=n;return 0;
}
static inline bool mulib_audio_jack_start(mulib_audio_jack *s){
    if(!s||!s->client||!mulib_audio_processor_valid(s->processor))return false;
    s->prepared_rate=jack_get_sample_rate(s->client);s->prepared_frames=jack_get_buffer_size(s->client);
    if(s->processor->prepare&&s->processor->prepare(s->state,s->prepared_rate,s->prepared_frames))return false;
    return !jack_set_process_callback(s->client,mulib_audio_jack_callback,s)&&!jack_activate(s->client);
}
static inline void mulib_audio_jack_stop(mulib_audio_jack *s){jack_deactivate(s->client);}
static inline bool mulib_audio_jack_open(mulib_audio_jack *s,const char *name,const char *const *inputs,const char *const *outputs,const char *midi_name){
    if(!s||!name||(!inputs&&s->inputs)||(!outputs&&s->outputs)||(!s->input&&s->inputs)||(!s->output&&s->outputs)||(!s->in_planes&&s->inputs)||(!s->out_planes&&s->outputs))return false;
    s->client=jack_client_open(name,JackNoStartServer,NULL);if(!s->client)return false;
    for(size_t i=0;i<s->inputs;i++){s->input[i]=jack_port_register(s->client,inputs[i],JACK_DEFAULT_AUDIO_TYPE,JackPortIsInput,0);if(!s->input[i])goto fail;}
    for(size_t i=0;i<s->outputs;i++){s->output[i]=jack_port_register(s->client,outputs[i],JACK_DEFAULT_AUDIO_TYPE,JackPortIsOutput,0);if(!s->output[i])goto fail;}
    s->midi=midi_name?jack_port_register(s->client,midi_name,JACK_DEFAULT_MIDI_TYPE,JackPortIsInput,0):NULL;
    if(midi_name&&!s->midi)goto fail;
    return true;
fail:jack_client_close(s->client);s->client=NULL;s->midi=NULL;return false;
}
static inline void mulib_audio_jack_close(mulib_audio_jack *s){if(s->client)jack_client_close(s->client);s->client=NULL;s->midi=NULL;}
#endif
#ifdef __cplusplus
}
#endif
#endif
