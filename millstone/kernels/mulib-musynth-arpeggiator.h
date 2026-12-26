/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-arpeggiator.h
 * Ordered arpeggio note selection, octave cycling, up/down/up-down.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_ARPEGGIATOR_H
#define MULIB_MUSYNTH_ARPEGGIATOR_H
#include "mulib-musynth-notestack.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline bool mulib_musynth_arpeggiator(const mulib_musynth_held_note *sorted,size_t n,size_t step,unsigned octaves,int mode,float *pitch){
    if(!sorted||!n||!octaves||n>SIZE_MAX/octaves)return false;
    size_t total=n*octaves,i;if(mode==2&&total>1){if(total>SIZE_MAX/2)return false;size_t period=2*total-2;i=step%period;if(i>=total)i=period-i;}else{i=step%total;if(mode<0)i=total-1-i;}
    *pitch=sorted[i%n].pitch+12.0f*(float)(i/n);return true;
}
#ifdef __cplusplus
}
#endif
#endif
