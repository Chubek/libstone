/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-unison.h
 * Symmetric cents spread and equal-power stereo pan for unison voices.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_UNISON_H
#define MULIB_MUSYNTH_UNISON_H
#include "mulib-dsp-phase.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline bool mulib_musynth_unison(size_t index,size_t count,double cents,double width,double *ratio,double *left,double *right){
    if(!count||index>=count||width<0||width>1)return false;
    double x=count==1?0:2*(double)index/(count-1)-1,p=(1+x*width)*MULIB_DSP_TAU/8;*ratio=exp2(cents*x/1200);*left=cos(p)/sqrt((double)count);*right=sin(p)/sqrt((double)count);return true;
}
#ifdef __cplusplus
}
#endif
#endif
