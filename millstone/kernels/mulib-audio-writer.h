/* SPDX-License-Identifier: MIT
 * @file mulib-audio-writer.h
 * Incremental little-endian PCM16 writing, clipping finite input, frame count tracked.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_WRITER_H
#define MULIB_AUDIO_WRITER_H
#include "mulib-audio-recovery.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{FILE *file;uint64_t frames;unsigned channels;}mulib_audio_writer;
static inline size_t mulib_audio_writer_write(mulib_audio_writer *w,const float *in,size_t frames){
    if(!w->channels||frames>SIZE_MAX/w->channels||frames>UINT64_MAX-w->frames)return 0;
    size_t done=0;for(;done<frames;done++){for(unsigned c=0;c<w->channels;c++){float x=in[done*w->channels+c];if(!isfinite(x))return done;int v=(int)lrintf(fmaxf(-1,fminf(32767.0f/32768,x))*32768);unsigned char b[2]={(unsigned char)(unsigned)v,(unsigned char)((unsigned)v>>8)};if(fwrite(b,1,2,w->file)!=2)return done;}++w->frames;}return done;
}
/* Write and finish a seekable RIFF/WAVE PCM16 stream. Must start at byte zero. */
static inline bool mulib_audio_writer_wav_begin(mulib_audio_writer *w,FILE *file,unsigned rate,unsigned channels){
    unsigned char header[44];if(!mulib_audio_recovery_wav(header,0,rate,channels)||fseek(file,0,SEEK_SET)||fwrite(header,1,44,file)!=44)return false;
    w->file=file;w->frames=0;w->channels=channels;return true;
}
static inline bool mulib_audio_writer_wav_finish(mulib_audio_writer *w,unsigned rate){
    unsigned char header[44];if(!mulib_audio_recovery_wav(header,w->frames,rate,w->channels)||fflush(w->file)||fseek(w->file,0,SEEK_SET)||fwrite(header,1,44,w->file)!=44||fflush(w->file))return false;return true;
}
#ifdef __cplusplus
}
#endif
#endif
