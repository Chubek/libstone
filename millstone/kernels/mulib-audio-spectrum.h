/* SPDX-License-Identifier: MIT
 * @file mulib-audio-spectrum.h
 * Compute one-sided amplitude and decibel spectrum from a real FFT.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_SPECTRUM_H
#define MULIB_AUDIO_SPECTRUM_H
#include "mulib-dsp-stft.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline bool mulib_audio_spectrum(double *out,size_t cap,const mulib_dsp_stft_complex *bins,size_t n,double window_gain,bool db){if(!n||cap<n/2+1||window_gain<=0)return false;for(size_t i=0;i<=n/2;i++){double m=hypot(bins[i].re,bins[i].im)*((i==0||i*2==n)?1:2)/(n*window_gain);out[i]=db?20*log10(fmax(m,1e-15)):m;}return true;}
#ifdef __cplusplus
}
#endif
#endif
