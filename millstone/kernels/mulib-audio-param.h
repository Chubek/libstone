/* SPDX-License-Identifier: MIT
 * @file mulib-audio-param.h
 * Linear, logarithmic, integer, and switched parameter mapping.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PARAM_H
#define MULIB_AUDIO_PARAM_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum{MULIB_AUDIO_PARAM_LINEAR,MULIB_AUDIO_PARAM_LOG,MULIB_AUDIO_PARAM_INTEGER,MULIB_AUDIO_PARAM_SWITCH}mulib_audio_param_kind;
typedef struct{uint32_t id;double min,max,def;mulib_audio_param_kind kind;}mulib_audio_param;
static inline bool mulib_audio_param_valid(mulib_audio_param p){return isfinite(p.min)&&isfinite(p.max)&&isfinite(p.def)&&p.max>p.min&&p.def>=p.min&&p.def<=p.max&&(p.kind!=MULIB_AUDIO_PARAM_LOG||p.min>0)&&p.kind>=MULIB_AUDIO_PARAM_LINEAR&&p.kind<=MULIB_AUDIO_PARAM_SWITCH;}
static inline double mulib_audio_param_value(mulib_audio_param p,double normalized){
    double t=fmin(1,fmax(0,normalized)),v=p.kind==MULIB_AUDIO_PARAM_LOG?exp((1-t)*log(p.min)+t*log(p.max)):(1-t)*p.min+t*p.max;
    if(p.kind==MULIB_AUDIO_PARAM_SWITCH)v=t<.5?p.min:p.max;
    if(p.kind==MULIB_AUDIO_PARAM_INTEGER)v=round(v);
    return fmin(p.max,fmax(p.min,v));
}
static inline double mulib_audio_param_normalize(mulib_audio_param p,double value){
    double v=fmin(p.max,fmax(p.min,value));return p.kind==MULIB_AUDIO_PARAM_LOG?(log(v)-log(p.min))/(log(p.max)-log(p.min)):(v-p.min)/(p.max-p.min);
}
#ifdef __cplusplus
}
#endif
#endif
