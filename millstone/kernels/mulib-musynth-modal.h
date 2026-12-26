/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-modal.h
 * Damped resonator bank driven by excitation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_MODAL_H
#define MULIB_MUSYNTH_MODAL_H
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
typedef struct{double y1,y2,a,b,gain;}mulib_musynth_mode;
static inline bool mulib_musynth_modal_set(mulib_musynth_mode *m,double hz,double rate,double decay,double gain){if(!(hz>0&&rate>2*hz&&decay>0)||!isfinite(gain))return false;double r=exp(-1/(rate*decay));m->a=2*r*cos(MULIB_DSP_TAU*hz/rate);m->b=-r*r;m->gain=gain;return true;}
static inline double mulib_musynth_modal_tick(mulib_musynth_mode *m,size_t n,double excite){double sum=0;for(size_t i=0;i<n;i++){double y=excite*m[i].gain+m[i].a*m[i].y1+m[i].b*m[i].y2;m[i].y2=m[i].y1;m[i].y1=y;sum+=y;}return sum;}
#ifdef __cplusplus
}
#endif
#endif
