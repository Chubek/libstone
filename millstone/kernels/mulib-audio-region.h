/* SPDX-License-Identifier: MIT
 * @file mulib-audio-region.h
 * Non-destructive clip region with source offset and checked split.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_REGION_H
#define MULIB_AUDIO_REGION_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t asset,start,source,length;}mulib_audio_region;
static inline bool mulib_audio_region_valid(mulib_audio_region r){return r.length&&r.length<=UINT64_MAX-r.start&&r.length<=UINT64_MAX-r.source;}
static inline bool mulib_audio_region_split(mulib_audio_region r,uint64_t at,mulib_audio_region *left,mulib_audio_region *right){if(!mulib_audio_region_valid(r)||at<=r.start||at-r.start>=r.length)return false;*left=*right=r;left->length=at-r.start;right->start=at;right->source+=left->length;right->length-=left->length;return true;}
#ifdef __cplusplus
}
#endif
#endif
