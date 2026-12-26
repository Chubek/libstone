/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-fm.h
 * Instantaneous-frequency modulation of a phase-continuous sine.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_FM_H
#define MULIB_MUSYNTH_FM_H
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
static inline double mulib_musynth_fm(mulib_dsp_phase *p,double carrier,double modulation_hz,double rate){if(rate<=0)return 0;return sin(MULIB_DSP_TAU*mulib_dsp_phase_tick(p,(carrier+modulation_hz)/rate));}
#ifdef __cplusplus
}
#endif
#endif
