/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-biquad-design.h
 * RBJ biquad coefficients, independently computed from filter history.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_BIQUAD_DESIGN_H
#define MULIB_DSP_BIQUAD_DESIGN_H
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
typedef enum{MULIB_DSP_LP,MULIB_DSP_HP,MULIB_DSP_BP,MULIB_DSP_NOTCH,MULIB_DSP_PEAK,MULIB_DSP_LOW_SHELF,MULIB_DSP_HIGH_SHELF}mulib_dsp_biquad_kind;
typedef struct{double b0,b1,b2,a1,a2;}mulib_dsp_biquad_coeff;
static inline bool mulib_dsp_biquad_design(mulib_dsp_biquad_coeff *o,mulib_dsp_biquad_kind kind,double rate,double hz,double q,double db){
    if(!o||!isfinite(rate)||!isfinite(hz)||!isfinite(q)||!isfinite(db)||rate<=0||hz<=0||hz>=rate/2||q<=0||fabs(db)>60)return false;
    double w=MULIB_DSP_TAU*hz/rate,c=cos(w),s=sin(w),a=s/(2*q),A=pow(10,db/40),b0,b1,b2,a0=1+a,a1=-2*c,a2=1-a;
    switch(kind){
    case MULIB_DSP_LP:b0=b2=(1-c)/2;b1=1-c;break;
    case MULIB_DSP_HP:b0=b2=(1+c)/2;b1=-(1+c);break;
    case MULIB_DSP_BP:b0=a;b1=0;b2=-a;break;
    case MULIB_DSP_NOTCH:b0=b2=1;b1=-2*c;break;
    case MULIB_DSP_PEAK:b0=1+a*A;b1=-2*c;b2=1-a*A;a0=1+a/A;a2=1-a/A;break;
    case MULIB_DSP_LOW_SHELF:{double k=2*sqrt(A)*a;b0=A*((A+1)-(A-1)*c+k);b1=2*A*((A-1)-(A+1)*c);b2=A*((A+1)-(A-1)*c-k);a0=(A+1)+(A-1)*c+k;a1=-2*((A-1)+(A+1)*c);a2=(A+1)+(A-1)*c-k;break;}
    case MULIB_DSP_HIGH_SHELF:{double k=2*sqrt(A)*a;b0=A*((A+1)+(A-1)*c+k);b1=-2*A*((A-1)+(A+1)*c);b2=A*((A+1)+(A-1)*c-k);a0=(A+1)-(A-1)*c+k;a1=2*((A-1)-(A+1)*c);a2=(A+1)-(A-1)*c-k;break;}
    default:return false;
    }
    o->b0=b0/a0;o->b1=b1/a0;o->b2=b2/a0;o->a1=a1/a0;o->a2=a2/a0;return isfinite(o->b0)&&isfinite(o->b1)&&isfinite(o->b2)&&isfinite(o->a1)&&isfinite(o->a2);
}
#ifdef __cplusplus
}
#endif
#endif
