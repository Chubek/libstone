/* SPDX-License-Identifier: MIT
 * @file mulib-audio-alsa.h
 * Optional ALSA interleaved float PCM provider, blocking worker-thread I/O.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_ALSA_H
#define MULIB_AUDIO_ALSA_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#ifdef MULIB_AUDIO_ENABLE_ALSA
#include <alsa/asoundlib.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
#ifdef MULIB_AUDIO_ENABLE_ALSA
typedef struct{snd_pcm_t *pcm;unsigned rate,channels;}mulib_audio_alsa;
static inline int mulib_audio_alsa_open(mulib_audio_alsa *s,const char *device,bool capture,unsigned rate,unsigned channels,unsigned latency_us){
    snd_pcm_t *p=NULL;int rc=snd_pcm_open(&p,device,capture?SND_PCM_STREAM_CAPTURE:SND_PCM_STREAM_PLAYBACK,0);if(rc<0)return rc;
    rc=snd_pcm_set_params(p,SND_PCM_FORMAT_FLOAT,SND_PCM_ACCESS_RW_INTERLEAVED,channels,rate,1,latency_us);
    if(rc<0){snd_pcm_close(p);return rc;}s->pcm=p;s->rate=rate;s->channels=channels;return 0;
}
static inline snd_pcm_sframes_t mulib_audio_alsa_write(mulib_audio_alsa *s,const float *p,snd_pcm_uframes_t n){snd_pcm_sframes_t rc=snd_pcm_writei(s->pcm,p,n);if(rc<0){int r=snd_pcm_recover(s->pcm,(int)rc,1);if(r<0)return r;rc=snd_pcm_writei(s->pcm,p,n);}return rc;}
static inline snd_pcm_sframes_t mulib_audio_alsa_read(mulib_audio_alsa *s,float *p,snd_pcm_uframes_t n){snd_pcm_sframes_t rc=snd_pcm_readi(s->pcm,p,n);if(rc<0){int r=snd_pcm_recover(s->pcm,(int)rc,1);if(r<0)return r;rc=snd_pcm_readi(s->pcm,p,n);}return rc;}
static inline void mulib_audio_alsa_close(mulib_audio_alsa *s){if(s->pcm)snd_pcm_close(s->pcm);s->pcm=NULL;}
/* Device hint enumeration (control thread). Provider strings are valid only
 * during the callback; it can copy them. Direction may be NULL for duplex. */
typedef bool (*mulib_audio_alsa_device_visit)(void*,const char*,const char*,const char*);
static inline int mulib_audio_alsa_enumerate(mulib_audio_alsa_device_visit visit,void *user){
    if(!visit)return -1;
    void **hints=NULL;int rc=snd_device_name_hint(-1,"pcm",&hints);if(rc<0)return rc;
    for(void **h=hints;h&&*h;h++){char *name=snd_device_name_get_hint(*h,"NAME"),*desc=snd_device_name_get_hint(*h,"DESC"),*io=snd_device_name_get_hint(*h,"IOID");bool more=!name||visit(user,name,desc,io);free(name);free(desc);free(io);if(!more)break;}
    snd_device_name_free_hint(hints);return 0;
}
#endif
#ifdef __cplusplus
}
#endif
#endif
