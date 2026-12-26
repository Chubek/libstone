/* SPDX-License-Identifier: MIT
 * @file mulib-midi-alsa.h
 * Optional nonblocking ALSA sequencer input/output for short MIDI messages.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MIDI_ALSA_H
#define MULIB_MIDI_ALSA_H
#include "mulib-midi-message.h"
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
typedef struct{snd_seq_t *seq;snd_midi_event_t *codec;int port;}mulib_midi_alsa;
static inline int mulib_midi_alsa_open(mulib_midi_alsa *s,const char *name){
    int r=snd_seq_open(&s->seq,"default",SND_SEQ_OPEN_DUPLEX,SND_SEQ_NONBLOCK);if(r<0)return r;
    snd_seq_set_client_name(s->seq,name);s->port=snd_seq_create_simple_port(s->seq,name,SND_SEQ_PORT_CAP_READ|SND_SEQ_PORT_CAP_WRITE|SND_SEQ_PORT_CAP_SUBS_READ|SND_SEQ_PORT_CAP_SUBS_WRITE,SND_SEQ_PORT_TYPE_MIDI_GENERIC|SND_SEQ_PORT_TYPE_APPLICATION);
    if(s->port<0){r=s->port;snd_seq_close(s->seq);s->seq=NULL;return r;}
    r=snd_midi_event_new(256,&s->codec);if(r<0){snd_seq_close(s->seq);s->seq=NULL;}return r;
}
static inline int mulib_midi_alsa_read(mulib_midi_alsa *s,mulib_midi_message *m){snd_seq_event_t *e=NULL;int r=snd_seq_event_input(s->seq,&e);if(r<0)return r;unsigned char data[3];snd_midi_event_reset_decode(s->codec);long n=snd_midi_event_decode(s->codec,data,sizeof data,e);if(n<1||n>3)return 0;m->status=data[0];m->data1=n>1?data[1]:0;m->data2=n>2?data[2]:0;m->length=(uint8_t)n;return mulib_midi_message_valid(*m)?1:0;}
static inline int mulib_midi_alsa_write(mulib_midi_alsa *s,mulib_midi_message m){if(!mulib_midi_message_valid(m))return -1;unsigned char data[3]={m.status,m.data1,m.data2};snd_seq_event_t e;snd_seq_ev_clear(&e);snd_midi_event_reset_encode(s->codec);if(snd_midi_event_encode(s->codec,data,m.length,&e)!=m.length)return -1;snd_seq_ev_set_source(&e,s->port);snd_seq_ev_set_subs(&e);snd_seq_ev_set_direct(&e);return snd_seq_event_output_direct(s->seq,&e);}
static inline void mulib_midi_alsa_close(mulib_midi_alsa *s){if(s->codec)snd_midi_event_free(s->codec);if(s->seq)snd_seq_close(s->seq);s->codec=NULL;s->seq=NULL;}
#endif
#ifdef __cplusplus
}
#endif
#endif
