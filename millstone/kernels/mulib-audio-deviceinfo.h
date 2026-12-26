/* SPDX-License-Identifier: MIT
 * @file mulib-audio-deviceinfo.h
 * Caller-backed device capability list and exact-rate/channel negotiation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_DEVICEINFO_H
#define MULIB_AUDIO_DEVICEINFO_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{const char *id,*name;unsigned inputs,outputs;const unsigned *rates;size_t rate_count;unsigned min_frames,max_frames;}mulib_audio_deviceinfo;
static inline bool mulib_audio_deviceinfo_accept(const mulib_audio_deviceinfo *d,unsigned in,unsigned out,unsigned rate,unsigned frames){
    if(in>d->inputs||out>d->outputs||frames<d->min_frames||frames>d->max_frames)return false;
    for(size_t j=0;j<d->rate_count;j++)if(d->rates[j]==rate)return true;
    return false;
}
#ifdef __cplusplus
}
#endif
#endif
