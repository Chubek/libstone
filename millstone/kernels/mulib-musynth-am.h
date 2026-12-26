/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-am.h
 * Conventional amplitude modulation and suppressed-carrier modulation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_AM_H
#define MULIB_MUSYNTH_AM_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline double mulib_musynth_am(double carrier,double modulator,double depth,bool suppressed){return carrier*((suppressed?0:1)+depth*modulator);}
#ifdef __cplusplus
}
#endif
#endif
