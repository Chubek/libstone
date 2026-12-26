/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-granular.h
 * Bounded caller-backed grains with independent rate and Hann envelopes.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_GRANULAR_H
#define MULIB_MUSYNTH_GRANULAR_H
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
typedef struct{double position,rate,gain;size_t age,duration;}mulib_musynth_grain;
static inline bool mulib_musynth_granular_spawn(mulib_musynth_grain *g,size_t n,double pos,double rate,double gain,size_t duration){if(!duration)return false;for(size_t i=0;i<n;i++)if(g[i].age>=g[i].duration){g[i].position=pos;g[i].rate=rate;g[i].gain=gain;g[i].age=0;g[i].duration=duration;return true;}return false;}
static inline double mulib_musynth_granular_tick(mulib_musynth_grain *g,size_t n,const float *sample,size_t frames){
    double y=0;for(size_t i=0;i<n;i++)if(g[i].age<g[i].duration){double p=g[i].position;if(p>=0&&p<frames){size_t j=(size_t)p,k=j+1<frames?j+1:j;double x=sample[j]+(p-j)*(sample[k]-sample[j]);y+=x*g[i].gain*(.5-.5*cos(MULIB_DSP_TAU*(g[i].age+.5)/g[i].duration));}g[i].position+=g[i].rate;++g[i].age;}return y;
}
#ifdef __cplusplus
}
#endif
#endif
