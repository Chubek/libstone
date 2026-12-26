/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-pm.h
 * Phase modulation and feedback operator.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_PM_H
#define MULIB_MUSYNTH_PM_H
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
typedef struct{mulib_dsp_phase phase;double previous;}mulib_musynth_pm;
static inline double mulib_musynth_pm_tick(mulib_musynth_pm *s,double hz,double rate,double mod_radians,double feedback){double y=sin(MULIB_DSP_TAU*mulib_dsp_phase_tick(&s->phase,hz/rate)+mod_radians+feedback*s->previous);s->previous=y;return y;}
#ifdef __cplusplus
}
#endif
#endif
