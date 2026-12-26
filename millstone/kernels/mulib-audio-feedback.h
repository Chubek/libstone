/* SPDX-License-Identifier: MIT
 * @file mulib-audio-feedback.h
 * Explicit feedback ring with split block read/write; delay must cover one render block.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_FEEDBACK_H
#define MULIB_AUDIO_FEEDBACK_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{float *samples;size_t delay,cursor;}mulib_audio_feedback;
static inline bool mulib_audio_feedback_read(const mulib_audio_feedback *s,float *out,size_t n){if(!s->delay||n>s->delay)return false;for(size_t i=0;i<n;i++)out[i]=s->samples[(s->cursor+i)%s->delay];return true;}
static inline bool mulib_audio_feedback_write(mulib_audio_feedback *s,const float *in,size_t n){if(!s->delay||n>s->delay)return false;for(size_t i=0;i<n;i++){s->samples[s->cursor]=in[i];s->cursor=(s->cursor+1)%s->delay;}return true;}
#ifdef __cplusplus
}
#endif
#endif
