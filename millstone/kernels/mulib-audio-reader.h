/* SPDX-License-Identifier: MIT
 * @file mulib-audio-reader.h
 * Incremental little-endian PCM16 data reader for a caller-positioned FILE stream.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_READER_H
#define MULIB_AUDIO_READER_H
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
typedef struct{FILE *file;uint64_t left;unsigned channels;}mulib_audio_reader;
static inline size_t mulib_audio_reader_read(mulib_audio_reader *r,float *out,size_t frames){
    if(!r->channels||frames>SIZE_MAX/r->channels)return 0;
    size_t done=0;for(;done<frames&&r->left;done++){for(unsigned c=0;c<r->channels;c++){unsigned char b[2];if(fread(b,1,2,r->file)!=2)return done;unsigned u=(unsigned)b[0]|((unsigned)b[1]<<8);out[done*r->channels+c]=(float)(u<32768?(int)u:(int)u-65536)/32768;}--r->left;}return done;
}
/* Parse RIFF/WAVE PCM16 stream, skipping arbitrary chunks (including odd padding).
 * Requires seekable binary file positioned at its RIFF header. */
static inline uint32_t mulib_audio_reader_le(const unsigned char *p,unsigned n){uint32_t x=0;for(unsigned i=0;i<n;i++)x|=(uint32_t)p[i]<<(8*i);return x;}
static inline bool mulib_audio_reader_wav(mulib_audio_reader *r,FILE *file,unsigned *rate){
    unsigned char b[16];if(fread(b,1,12,file)!=12||memcmp(b,"RIFF",4)||memcmp(b+8,"WAVE",4))return false;
    uint32_t left=mulib_audio_reader_le(b+4,4);if(left<4)return false;left-=4;unsigned ch=0,hz=0;
    while(left>=8){if(fread(b,1,8,file)!=8)return false;left-=8;uint32_t size=mulib_audio_reader_le(b+4,4);uint64_t padded=(uint64_t)size+(size&1u);if(padded>left)return false;
        if(!memcmp(b,"fmt ",4)){if(size<16||fread(b,1,16,file)!=16||mulib_audio_reader_le(b,2)!=1||mulib_audio_reader_le(b+14,2)!=16)return false;ch=mulib_audio_reader_le(b+2,2);hz=mulib_audio_reader_le(b+4,4);if(!ch||!hz||mulib_audio_reader_le(b+12,2)!=ch*2u||padded-16>LONG_MAX||fseek(file,(long)(padded-16),SEEK_CUR))return false;}
        else if(!memcmp(b,"data",4)){if(!ch||size%(2u*ch))return false;r->file=file;r->channels=ch;r->left=size/(2u*ch);*rate=hz;return true;}
        else if(padded>LONG_MAX||fseek(file,(long)padded,SEEK_CUR))return false;
        left-=(uint32_t)padded;
    }return false;
}
#ifdef __cplusplus
}
#endif
#endif
