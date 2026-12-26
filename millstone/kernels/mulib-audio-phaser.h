/* SPDX-License-Identifier: MIT
 * @file mulib-audio-phaser.h
 * Allpass cascade and dry/wet blend.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PHASER_H
#define MULIB_AUDIO_PHASER_H
#include "mulib-dsp-allpass.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline double mulib_audio_phaser(mulib_dsp_allpass *stages,size_t n,double x,double coefficient,double wet){double y=x;coefficient=fmax(-.999,fmin(.999,coefficient));for(size_t i=0;i<n;i++){stages[i].g=coefficient;y=mulib_dsp_allpass_tick(stages+i,y);}return (1-wet)*x+wet*y;}
#ifdef __cplusplus
}
#endif
#endif
