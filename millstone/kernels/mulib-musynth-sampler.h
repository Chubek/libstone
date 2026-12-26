/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-sampler.h
 * Fractional mono sample playhead, forward/reverse, optional loop region.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_SAMPLER_H
#define MULIB_MUSYNTH_SAMPLER_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{const float *sample;size_t frames,loop_start,loop_end;double position,step;bool loop,active;}mulib_musynth_sampler;
static inline float mulib_musynth_sampler_tick(mulib_musynth_sampler *s){
    if(!s->active||!s->sample||!isfinite(s->position)||s->position<0||s->position>=s->frames){s->active=false;return 0;}
    size_t i=(size_t)s->position,j=i+1<s->frames?i+1:i;
    bool loop=s->loop&&s->loop_start<s->loop_end&&s->loop_end<=s->frames;
    if(loop&&i+1==s->loop_end)j=s->loop_start;
    float y=(float)(s->sample[i]+(s->position-i)*(s->sample[j]-s->sample[i]));s->position+=s->step;
    if(loop&&((s->step>=0&&s->position>=s->loop_end)||(s->step<0&&s->position<s->loop_start))){double n=s->loop_end-s->loop_start;s->position=s->loop_start+fmod(fmod(s->position-s->loop_start,n)+n,n);}
    return y;
}
#ifdef __cplusplus
}
#endif
#endif
