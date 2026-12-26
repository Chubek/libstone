/* SPDX-License-Identifier: MIT
 * @file mulib-music-chord.h
 * Construct chords from supplied intervals and rotate inversions.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSIC_CHORD_H
#define MULIB_MUSIC_CHORD_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline bool mulib_music_chord(int *out,size_t cap,int root,const int *intervals,size_t n,size_t inversion){
    if(!n||n>cap||inversion>=n)return false;
    for(size_t i=0;i<n;i++){size_t j=(i+inversion)%n;int64_t x=(int64_t)root+intervals[j]+(j<inversion?12:0);if(x<INT_MIN||x>INT_MAX)return false;out[i]=(int)x;}return true;
}
#ifdef __cplusplus
}
#endif
#endif
