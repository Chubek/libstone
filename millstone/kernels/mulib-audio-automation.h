/* SPDX-License-Identifier: MIT
 * @file mulib-audio-automation.h
 * Bounded sorted sample-frame automation lane with replace and interpolation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_AUTOMATION_H
#define MULIB_AUDIO_AUTOMATION_H
#include "mulib-audio-curve.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t frame;double value;mulib_audio_curve_kind curve;}mulib_audio_automation_point;
typedef struct{mulib_audio_automation_point *points;size_t count,cap;}mulib_audio_automation;
static inline bool mulib_audio_automation_set(mulib_audio_automation *a,mulib_audio_automation_point p){
    if(!isfinite(p.value))return false;
    size_t i=0;while(i<a->count&&a->points[i].frame<p.frame)++i;if(i<a->count&&a->points[i].frame==p.frame){a->points[i]=p;return true;}if(a->count>=a->cap)return false;memmove(a->points+i+1,a->points+i,(a->count-i)*sizeof(*a->points));a->points[i]=p;++a->count;return true;
}
static inline double mulib_audio_automation_at(const mulib_audio_automation *a,uint64_t frame,double fallback){if(!a->count)return fallback;if(frame<=a->points[0].frame)return a->points[0].value;size_t i=0;while(i+1<a->count&&frame>=a->points[i+1].frame)++i;if(i+1==a->count)return a->points[i].value;const mulib_audio_automation_point *p=a->points+i;return mulib_audio_curve(p->value,p[1].value,(double)(frame-p->frame)/(double)(p[1].frame-p->frame),p->curve);}
#ifdef __cplusplus
}
#endif
#endif
