/* SPDX-License-Identifier: MIT
 * @file mulib-audio-punch.h
 * Intersect recording block with a configured sample-frame punch interval.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PUNCH_H
#define MULIB_AUDIO_PUNCH_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline bool mulib_audio_punch(uint64_t position,size_t frames,uint64_t in,uint64_t out,size_t *offset,size_t *count){
    if(out<=in||frames>UINT64_MAX-position)return false;
    uint64_t a=position>in?position:in,b=position+frames<out?position+frames:out;if(b<=a){*offset=*count=0;return true;}*offset=(size_t)(a-position);*count=(size_t)(b-a);return true;
}
#ifdef __cplusplus
}
#endif
#endif
