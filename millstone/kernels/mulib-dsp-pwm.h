/* SPDX-License-Identifier: MIT
 * @file mulib-dsp-pwm.h
 * Pulse oscillator with per-sample duty cycle modulation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_DSP_PWM_H
#define MULIB_DSP_PWM_H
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
static inline double mulib_dsp_pwm(mulib_dsp_oscillator *o,double hz,double rate,double duty){o->wave=MULIB_DSP_PULSE;o->width=fmin(.999,fmax(.001,duty));return mulib_dsp_oscillator_tick(o,hz,rate);}
#ifdef __cplusplus
}
#endif
#endif
