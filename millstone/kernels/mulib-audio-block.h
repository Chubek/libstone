/* SPDX-License-Identifier: MIT
 * @file mulib-audio-block.h
 * Borrowed planar or interleaved audio views. Stride is measured in floats.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_BLOCK_H
#define MULIB_AUDIO_BLOCK_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct { float *const *planes; size_t channels, frames, stride; } mulib_audio_block;
static inline bool mulib_audio_block_valid(mulib_audio_block b) {
    if (!b.planes || !b.channels || !b.stride || (b.frames && b.frames-1 > (SIZE_MAX/sizeof(float)-1)/b.stride)) return false;
    for(size_t c=0;c<b.channels;c++) if(!b.planes[c]) return false;
    return true;
}
static inline void mulib_audio_block_clear(mulib_audio_block b) {
    for(size_t c=0;c<b.channels;c++) for(size_t i=0;i<b.frames;i++) b.planes[c][i*b.stride]=0;
}
/* Corresponding channels may be identical; partial overlap is unsupported. */
static inline bool mulib_audio_block_copy(mulib_audio_block dst,mulib_audio_block src) {
    if(!mulib_audio_block_valid(dst)||!mulib_audio_block_valid(src)||dst.channels!=src.channels||dst.frames!=src.frames)return false;
    for(size_t c=0;c<src.channels;c++)for(size_t i=0;i<src.frames;i++)dst.planes[c][i*dst.stride]=src.planes[c][i*src.stride];
    return true;
}
#ifdef __cplusplus
}
#endif
#endif
