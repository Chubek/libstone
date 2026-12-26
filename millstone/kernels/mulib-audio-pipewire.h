/* SPDX-License-Identifier: MIT
 * @file mulib-audio-pipewire.h
 * Optional native PipeWire output-stream process callback using negotiated interleaved F32 buffers.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PIPEWIRE_H
#define MULIB_AUDIO_PIPEWIRE_H
#include "mulib-audio-process.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#ifdef MULIB_AUDIO_ENABLE_PIPEWIRE
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/pod/builder.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
#ifdef MULIB_AUDIO_ENABLE_PIPEWIRE
typedef struct{struct pw_stream *stream;const mulib_audio_processor *processor;void *state;unsigned channels;double rate;size_t max_frames;float **planes;uint64_t position;}mulib_audio_pipewire;
static inline void mulib_audio_pipewire_process(void *user){
    mulib_audio_pipewire *s=(mulib_audio_pipewire*)user;struct pw_buffer *b=pw_stream_dequeue_buffer(s->stream);if(!b)return;
    struct spa_buffer *buf=b->buffer;if(!buf->n_datas||!buf->datas[0].data||!buf->datas[0].chunk||!s->channels){pw_stream_queue_buffer(s->stream,b);return;}
    struct spa_data *d=&buf->datas[0];size_t stride=sizeof(float)*s->channels,n=d->maxsize/stride;
    if(n>s->max_frames)n=s->max_frames;
    if(b->requested&&n>b->requested)n=b->requested;
    for(unsigned i=0;i<s->channels;i++)s->planes[i]=(float*)d->data+i;
    mulib_audio_block o={s->planes,s->channels,n,s->channels};mulib_audio_process_context c={s->position,s->rate,n,NULL,0,&o,1,NULL,0,NULL};
    if(s->processor->process(s->state,&c))mulib_audio_block_clear(o);
    s->position+=n;d->chunk->offset=0;d->chunk->stride=(int32_t)stride;d->chunk->size=(uint32_t)(n*stride);pw_stream_queue_buffer(s->stream,b);
}
/* Open a native output stream on caller's PipeWire loop. The caller must run
 * the loop and stop it (or serialize with it) before destroying the stream. */
static inline int mulib_audio_pipewire_open(mulib_audio_pipewire *s,struct pw_loop *loop,const char *name){
    if(!s||!loop||!name||!s->processor||!mulib_audio_processor_valid(s->processor)||!s->planes||!s->channels||s->channels>SPA_AUDIO_MAX_CHANNELS||!s->max_frames||!isfinite(s->rate)||s->rate<1||s->rate>UINT32_MAX)return -1;
    if(s->processor->prepare&&s->processor->prepare(s->state,s->rate,s->max_frames))return -1;
#ifdef __cplusplus
    static const struct pw_stream_events events=[](){struct pw_stream_events v={};v.version=PW_VERSION_STREAM_EVENTS;v.process=mulib_audio_pipewire_process;return v;}();
#else
    static const struct pw_stream_events events={.version=PW_VERSION_STREAM_EVENTS,.process=mulib_audio_pipewire_process};
#endif
    s->stream=pw_stream_new_simple(loop,name,pw_properties_new(PW_KEY_MEDIA_TYPE,"Audio",PW_KEY_MEDIA_CATEGORY,"Playback",PW_KEY_MEDIA_ROLE,"Music",NULL),&events,s);
    if(!s->stream)return -1;
    uint8_t bytes[1024];struct spa_pod_builder builder=SPA_POD_BUILDER_INIT(bytes,sizeof bytes);
#ifdef __cplusplus
    struct spa_audio_info_raw info={};
#else
    struct spa_audio_info_raw info={0};
#endif
    info.format=SPA_AUDIO_FORMAT_F32;info.rate=(uint32_t)s->rate;info.channels=s->channels;
    const struct spa_pod *params[1]={spa_format_audio_raw_build(&builder,SPA_PARAM_EnumFormat,&info)};
    int rc=pw_stream_connect(s->stream,PW_DIRECTION_OUTPUT,PW_ID_ANY,(enum pw_stream_flags)(PW_STREAM_FLAG_AUTOCONNECT|PW_STREAM_FLAG_MAP_BUFFERS|PW_STREAM_FLAG_RT_PROCESS),params,1);
    if(rc<0){pw_stream_destroy(s->stream);s->stream=NULL;}return rc;
}
static inline void mulib_audio_pipewire_close(mulib_audio_pipewire *s){if(s->stream)pw_stream_destroy(s->stream);s->stream=NULL;}
#endif
#ifdef __cplusplus
}
#endif
#endif
