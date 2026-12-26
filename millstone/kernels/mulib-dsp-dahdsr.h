/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-dahdsr.h
 * Delay/attack/hold/decay/sustain/release envelope.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_DAHDSR_H
#define MULIB_DSP_DAHDSR_H
#include "mulib-dsp-adsr.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{mulib_dsp_adsr env;size_t delay,hold,left;unsigned phase;}mulib_dsp_dahdsr;
static inline void mulib_dsp_dahdsr_on(mulib_dsp_dahdsr *s){s->phase=1;s->left=s->delay;s->env.value=0;s->env.stage=MULIB_ADSR_IDLE;}
static inline void mulib_dsp_dahdsr_off(mulib_dsp_dahdsr *s){s->phase=0;mulib_dsp_adsr_stage_set(&s->env,MULIB_ADSR_RELEASE,s->env.release,0);}
static inline double mulib_dsp_dahdsr_tick(mulib_dsp_dahdsr *s){
    if(s->phase==1){if(s->left){--s->left;return 0;}mulib_dsp_adsr_on(&s->env,true);s->phase=2;}
    if(s->phase==2&&!s->env.left){s->phase=3;s->left=s->hold;}
    if(s->phase==3){if(s->left){--s->left;return 1;}s->phase=0;}
    return mulib_dsp_adsr_tick(&s->env);
}
#ifdef __cplusplus
}
#endif
#endif
