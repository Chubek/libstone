/* SPDX-License-Identifier: MIT
 * @file mulib-audio-recovery.h
 * Recover complete PCM frames from recorded byte length; compute RIFF PCM16 header.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_RECOVERY_H
#define MULIB_AUDIO_RECOVERY_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline uint64_t mulib_audio_recovery_frames(uint64_t bytes,unsigned channels){return channels?bytes/(2u*(uint64_t)channels):0;}
static inline void mulib_audio_recovery_le(unsigned char *p,uint32_t v,unsigned n){for(unsigned i=0;i<n;i++)p[i]=(unsigned char)(v>>(8*i));}
static inline bool mulib_audio_recovery_wav(unsigned char header[44],uint64_t frames,unsigned rate,unsigned channels){
    if(!channels||channels>UINT16_MAX/2||!rate||rate>UINT32_MAX/(channels*2u)||frames>(UINT32_MAX-36)/(channels*2u))return false;
    uint32_t bytes=(uint32_t)(frames*channels*2u);memset(header,0,44);memcpy(header,"RIFF",4);mulib_audio_recovery_le(header+4,bytes+36,4);memcpy(header+8,"WAVEfmt ",8);mulib_audio_recovery_le(header+16,16,4);header[20]=1;mulib_audio_recovery_le(header+22,channels,2);mulib_audio_recovery_le(header+24,rate,4);mulib_audio_recovery_le(header+28,rate*channels*2u,4);mulib_audio_recovery_le(header+32,channels*2u,2);header[34]=16;memcpy(header+36,"data",4);mulib_audio_recovery_le(header+40,bytes,4);return true;
}
#ifdef __cplusplus
}
#endif
#endif
