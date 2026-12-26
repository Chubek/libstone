/* SPDX-License-Identifier: MIT
 * @file mulib-audio-null.h
 * Deterministic hardware-free processing driver.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_NULL_H
#define MULIB_AUDIO_NULL_H
#include "mulib-audio-offline.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t frames,blocks;double squares,peak;}mulib_audio_null;
static inline bool mulib_audio_null_sink(void *user,const mulib_audio_process_context *ctx){
    mulib_audio_null *s=(mulib_audio_null*)user;if(ctx->frames>UINT64_MAX-s->frames||s->blocks==UINT64_MAX)return false;
    for(size_t b=0;b<ctx->output_count;b++){mulib_audio_block o=ctx->outputs[b];for(size_t c=0;c<o.channels;c++)for(size_t i=0;i<o.frames;i++){double x=o.planes[c][i*o.stride];if(!isfinite(x))return false;s->squares+=x*x;s->peak=fmax(s->peak,fabs(x));}}
    s->frames+=ctx->frames;++s->blocks;return isfinite(s->squares);
}
#ifdef __cplusplus
}
#endif
#endif
