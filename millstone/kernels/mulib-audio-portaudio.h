/* SPDX-License-Identifier: MIT
 * @file mulib-audio-portaudio.h
 * Optional PortAudio callback adapter for noninterleaved float buffers.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PORTAUDIO_H
#define MULIB_AUDIO_PORTAUDIO_H
#include "mulib-audio-process.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#ifdef MULIB_AUDIO_ENABLE_PORTAUDIO
#include <portaudio.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
#ifdef MULIB_AUDIO_ENABLE_PORTAUDIO
typedef struct{PaStream *stream;const mulib_audio_processor *processor;void *state;double rate;size_t inputs,outputs,max_frames;uint64_t position;}mulib_audio_portaudio;
static inline int mulib_audio_portaudio_callback(const void *in,void *out,unsigned long n,const PaStreamCallbackTimeInfo *time,PaStreamCallbackFlags flags,void *user){
    (void)time;(void)flags;mulib_audio_portaudio *s=(mulib_audio_portaudio*)user;
    mulib_audio_block i={(float *const*)in,s->inputs,n,1},o={(float *const*)out,s->outputs,n,1};
    if(n>s->max_frames||(s->inputs&&!in)||(s->outputs&&!out)){if(out)mulib_audio_block_clear(o);return paAbort;}
    mulib_audio_process_context c={s->position,s->rate,n,s->inputs?&i:NULL,!!s->inputs,s->outputs?&o:NULL,!!s->outputs,NULL,0,NULL};int rc=s->processor->process(s->state,&c);s->position+=n;if(rc&&out)mulib_audio_block_clear(o);return rc?paAbort:paContinue;
}
static inline PaError mulib_audio_portaudio_open(mulib_audio_portaudio *s){if(!mulib_audio_processor_valid(s->processor)||s->max_frames>ULONG_MAX||s->inputs>INT_MAX||s->outputs>INT_MAX)return paInvalidFlag;if(s->processor->prepare&&s->processor->prepare(s->state,s->rate,s->max_frames))return paInternalError;return Pa_OpenDefaultStream(&s->stream,(int)s->inputs,(int)s->outputs,paFloat32|paNonInterleaved,s->rate,(unsigned long)s->max_frames,mulib_audio_portaudio_callback,s);}
static inline PaError mulib_audio_portaudio_start(mulib_audio_portaudio *s){return Pa_StartStream(s->stream);}
static inline PaError mulib_audio_portaudio_close(mulib_audio_portaudio *s){return Pa_CloseStream(s->stream);}
typedef bool (*mulib_audio_portaudio_device_visit)(void*,PaDeviceIndex,const PaDeviceInfo*);
static inline PaError mulib_audio_portaudio_enumerate(mulib_audio_portaudio_device_visit visit,void *user){
    if(!visit)return paBadBufferPtr;
    PaDeviceIndex n=Pa_GetDeviceCount();if(n<0)return n;
    for(PaDeviceIndex i=0;i<n;i++){const PaDeviceInfo *d=Pa_GetDeviceInfo(i);if(d&&!visit(user,i,d))break;}
    return paNoError;
}
#endif
#ifdef __cplusplus
}
#endif
#endif
