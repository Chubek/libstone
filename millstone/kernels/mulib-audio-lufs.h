/* SPDX-License-Identifier: MIT
 * @file mulib-audio-lufs.h
 * BS.1770 48 kHz K weighting and gated integrated loudness from 400 ms block energies.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_LUFS_H
#define MULIB_AUDIO_LUFS_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{double z[2][2];}mulib_audio_lufs_filter;
static inline double mulib_audio_lufs_weight(mulib_audio_lufs_filter *s,double x){
    static const double b[2][3]={{1.53512485958697,-2.69169618940638,1.19839281085285},{1,-2,1}};
    static const double a[2][2]={{-1.69065929318241,.73248077421585},{-1.99004745483398,.99007225036621}};
    for(unsigned i=0;i<2;i++){double y=b[i][0]*x+s->z[i][0];s->z[i][0]=b[i][1]*x-a[i][0]*y+s->z[i][1];s->z[i][1]=b[i][2]*x-a[i][1]*y;x=y;}return x;
}
static inline double mulib_audio_lufs_energy(double energy){return energy>0?-.691+10*log10(energy):-INFINITY;}
static inline double mulib_audio_lufs_integrated(const double *weighted_energy,size_t n){
    double absolute=pow(10,(-70+.691)/10),sum=0;size_t count=0;for(size_t i=0;i<n;i++)if(isfinite(weighted_energy[i])&&weighted_energy[i]>=absolute){sum+=weighted_energy[i];++count;}if(!count)return -INFINITY;
    double gate=fmax(absolute,sum/count*.1);sum=0;count=0;for(size_t i=0;i<n;i++)if(isfinite(weighted_energy[i])&&weighted_energy[i]>=gate){sum+=weighted_energy[i];++count;}return count?mulib_audio_lufs_energy(sum/count):-INFINITY;
}
/* 48 kHz, caller maintains K filters per channel, supplies BS.1770 channel
 * weights (0 for LFE, 1 for front, 1.41 for surround). Output is block mean energy. */
static inline double mulib_audio_lufs_block(mulib_audio_lufs_filter *filters,const float *pcm,size_t frames,size_t channels,const double *weights){
    if(!frames||!channels||frames>SIZE_MAX/channels)return 0;
    double sum=0;for(size_t i=0;i<frames;i++)for(size_t c=0;c<channels;c++){double x=mulib_audio_lufs_weight(filters+c,pcm[i*channels+c]);sum+=weights[c]*x*x;}return sum/frames;
}
#ifdef __cplusplus
}
#endif
#endif
