/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-waveguide.h
 * Bidirectional digital waveguide with reflective ends and junction excitation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_WAVEGUIDE_H
#define MULIB_MUSYNTH_WAVEGUIDE_H
#include "mulib-dsp-fractionaldelay.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{mulib_dsp_fractionaldelay left,right;double delay_left,delay_right;float reflect_left,reflect_right;}mulib_musynth_waveguide;
static inline float mulib_musynth_waveguide_tick(mulib_musynth_waveguide *s,float excitation){float a=mulib_dsp_fractionaldelay_read(&s->left,s->delay_left),b=mulib_dsp_fractionaldelay_read(&s->right,s->delay_right);mulib_dsp_fractionaldelay_write(&s->left,excitation+s->reflect_left*b);mulib_dsp_fractionaldelay_write(&s->right,excitation+s->reflect_right*a);return .5f*(a+b);}
#ifdef __cplusplus
}
#endif
#endif
