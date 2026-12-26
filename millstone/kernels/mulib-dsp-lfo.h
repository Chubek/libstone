/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-lfo.h
 * Free-running or retriggerable LFO with bipolar/unipolar output.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_LFO_H
#define MULIB_DSP_LFO_H
#include "mulib-dsp-oscillator.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{mulib_dsp_oscillator osc;double hz,depth;bool unipolar;}mulib_dsp_lfo;
static inline void mulib_dsp_lfo_reset(mulib_dsp_lfo *s,double phase){s->osc.phase.value=mulib_dsp_phase_wrap(phase);}
static inline double mulib_dsp_lfo_tick(mulib_dsp_lfo *s,double rate){double y=mulib_dsp_oscillator_tick(&s->osc,s->hz,rate);return s->depth*(s->unipolar?(y+1)*.5:y);}
#ifdef __cplusplus
}
#endif
#endif
