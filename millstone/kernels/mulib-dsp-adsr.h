/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-adsr.h
 * Sample-count ADSR with exact transitions, zero-duration stages and legato retrigger.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_ADSR_H
#define MULIB_DSP_ADSR_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum{MULIB_ADSR_IDLE,MULIB_ADSR_ATTACK,MULIB_ADSR_DECAY,MULIB_ADSR_SUSTAIN,MULIB_ADSR_RELEASE}mulib_dsp_adsr_stage;
typedef struct{size_t attack,decay,release,left;double sustain,value,step,target;mulib_dsp_adsr_stage stage;}mulib_dsp_adsr;
static inline void mulib_dsp_adsr_stage_set(mulib_dsp_adsr *e,mulib_dsp_adsr_stage stage,size_t n,double target){
    e->stage=stage;e->left=n;e->target=target;e->step=n?(target-e->value)/n:0;if(!n)e->value=target;
}
static inline void mulib_dsp_adsr_on(mulib_dsp_adsr *e,bool retrigger){if(retrigger)e->value=0;mulib_dsp_adsr_stage_set(e,MULIB_ADSR_ATTACK,e->attack,1);}
static inline void mulib_dsp_adsr_off(mulib_dsp_adsr *e){if(e->stage!=MULIB_ADSR_IDLE)mulib_dsp_adsr_stage_set(e,MULIB_ADSR_RELEASE,e->release,0);}
static inline double mulib_dsp_adsr_tick(mulib_dsp_adsr *e){
    for(unsigned i=0;i<3;i++){
        if(e->left){--e->left;e->value=e->left?e->value+e->step:e->target;return e->value;}
        switch(e->stage){
        case MULIB_ADSR_ATTACK:mulib_dsp_adsr_stage_set(e,MULIB_ADSR_DECAY,e->decay,e->sustain);break;
        case MULIB_ADSR_DECAY:e->stage=MULIB_ADSR_SUSTAIN;e->value=e->sustain;break;
        case MULIB_ADSR_RELEASE:e->stage=MULIB_ADSR_IDLE;e->value=0;break;
        default:return e->value;
        }
    }return e->value;
}
#ifdef __cplusplus
}
#endif
#endif
