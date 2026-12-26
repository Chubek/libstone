/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-follower.h
 * Rectified attack/release envelope follower.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_FOLLOWER_H
#define MULIB_DSP_FOLLOWER_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{double value,attack,release;}mulib_dsp_follower;
static inline bool mulib_dsp_follower_init(mulib_dsp_follower *s,double rate,double attack,double release){
    if(!s||!isfinite(rate)||rate<=0||!isfinite(attack)||attack<0||!isfinite(release)||release<0)return false;
    s->value=0;s->attack=attack?exp(-1/(rate*attack)):0;s->release=release?exp(-1/(rate*release)):0;return true;
}
static inline double mulib_dsp_follower_tick(mulib_dsp_follower *s,double x){x=fabs(x);double a=x>s->value?s->attack:s->release;s->value=x+a*(s->value-x);return s->value;}
#ifdef __cplusplus
}
#endif
#endif
