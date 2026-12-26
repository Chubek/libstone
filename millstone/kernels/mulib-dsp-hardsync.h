/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-hardsync.h
 * Hard-reset slave at master wrap; caller handles discontinuity correction for nonsine waves.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_HARDSYNC_H
#define MULIB_DSP_HARDSYNC_H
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
typedef struct{mulib_dsp_phase master,slave;}mulib_dsp_hardsync;
static inline double mulib_dsp_hardsync_tick(mulib_dsp_hardsync *s,double master_step,double slave_step){
    double y=sin(MULIB_DSP_TAU*s->slave.value),next=s->master.value+master_step;
    s->slave.value=mulib_dsp_phase_wrap(s->slave.value+slave_step);
    if(next>=1&&master_step>0)s->slave.value=mulib_dsp_phase_wrap((next-floor(next))*slave_step/master_step);
    s->master.value=mulib_dsp_phase_wrap(next);return y;
}
#ifdef __cplusplus
}
#endif
#endif
