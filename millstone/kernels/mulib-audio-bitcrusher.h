/* SPDX-License-Identifier: MIT
 * @file mulib-audio-bitcrusher.h
 * Bit-depth quantization and sample hold decimation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_BITCRUSHER_H
#define MULIB_AUDIO_BITCRUSHER_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{float value;size_t period,left;unsigned bits;}mulib_audio_bitcrusher;
static inline float mulib_audio_bitcrusher_tick(mulib_audio_bitcrusher *s,float x){
    if(!s->left){unsigned b=s->bits<2?2:s->bits>24?24:s->bits;double q=(1u<<(b-1))-1;s->value=(float)(round(fmax(-1,fmin(1,x))*q)/q);s->left=s->period?s->period:1;}--s->left;return s->value;
}
#ifdef __cplusplus
}
#endif
#endif
