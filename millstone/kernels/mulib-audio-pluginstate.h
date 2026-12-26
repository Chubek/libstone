/* SPDX-License-Identifier: MIT
 * @file mulib-audio-pluginstate.h
 * Bounded little-endian plugin state blob framing with format magic, version and length.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PLUGINSTATE_H
#define MULIB_AUDIO_PLUGINSTATE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline bool mulib_audio_pluginstate_encode(unsigned char *dst,size_t cap,uint32_t version,const void *data,size_t n,size_t *written){
    if(cap<12||n>cap-12||n>UINT32_MAX||(!data&&n)||!dst||!written)return false;
    memcpy(dst,"MUPS",4);for(unsigned i=0;i<4;i++){dst[4+i]=(unsigned char)(version>>(i*8));dst[8+i]=(unsigned char)((uint32_t)n>>(i*8));}if(n)memcpy(dst+12,data,n);*written=n+12;return true;
}
static inline bool mulib_audio_pluginstate_decode(const unsigned char *src,size_t len,uint32_t *version,const unsigned char **data,size_t *n){
    if(!src||len<12||memcmp(src,"MUPS",4))return false;
    uint32_t v=0,s=0;for(unsigned i=0;i<4;i++){v|=(uint32_t)src[4+i]<<(i*8);s|=(uint32_t)src[8+i]<<(i*8);}if(s!=len-12)return false;*version=v;*data=src+12;*n=s;return true;
}
#ifdef __cplusplus
}
#endif
#endif
