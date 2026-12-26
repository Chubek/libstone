/* SPDX-License-Identifier: MIT
 * @file mulib-audio-comping.h
 * Resolve nonoverlapping selected recording slices to their source take.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_COMPING_H
#define MULIB_AUDIO_COMPING_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t start,length,take,offset;}mulib_audio_comp_slice;
static inline bool mulib_audio_comping_validate(const mulib_audio_comp_slice *s,size_t n){for(size_t i=0;i<n;i++)if(!s[i].length||s[i].length>UINT64_MAX-s[i].start||s[i].length>UINT64_MAX-s[i].offset||(i&&s[i].start<s[i-1].start+s[i-1].length))return false;return true;}
static inline bool mulib_audio_comping_at(const mulib_audio_comp_slice *s,size_t n,uint64_t frame,uint64_t *take,uint64_t *source){for(size_t i=0;i<n;i++)if(frame>=s[i].start&&frame-s[i].start<s[i].length){*take=s[i].take;*source=s[i].offset+frame-s[i].start;return true;}return false;}
#ifdef __cplusplus
}
#endif
#endif
