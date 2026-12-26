/* SPDX-License-Identifier: MIT
 * @file mulib-music-grid.h
 * Checked nearest, floor and ceiling tick snapping.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSIC_GRID_H
#define MULIB_MUSIC_GRID_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline uint64_t mulib_music_grid(uint64_t tick,uint64_t step,int direction){
    if(!step)return tick;
    uint64_t r=tick%step,base=tick-r;
    if(r&&(direction>0||(direction==0&&r>=step-r))&&base<=UINT64_MAX-step)return base+step;
    return base;
}
#ifdef __cplusplus
}
#endif
#endif
