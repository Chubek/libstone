/* SPDX-License-Identifier: MIT
 * @file mulib-music-tempomap.h
 * Piecewise constant or linearly ramped BPM in tick space; integrate reciprocal tempo.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSIC_TEMPOMAP_H
#define MULIB_MUSIC_TEMPOMAP_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t tick;double bpm;bool ramp;}mulib_music_tempo_point;
static inline bool mulib_music_tempomap_seconds(const mulib_music_tempo_point *p,size_t n,unsigned ppq,uint64_t tick,double *seconds){
    if(!n||!ppq||p[0].tick)return false;
    for(size_t i=0;i<n;i++)if(!isfinite(p[i].bpm)||p[i].bpm<=0||(i&&p[i].tick<=p[i-1].tick))return false;
    double sum=0;for(size_t i=0;i<n&&tick>p[i].tick;i++){
        uint64_t end=i+1<n&&p[i+1].tick<tick?p[i+1].tick:tick;double d=(double)(end-p[i].tick),b=p[i].bpm;
        if(p[i].ramp&&i+1<n&&p[i+1].bpm!=b){double slope=(p[i+1].bpm-b)/(double)(p[i+1].tick-p[i].tick);sum+=60.0/ppq*log1p(slope*d/b)/slope;}else sum+=60.0/ppq*d/b;
    }if(!isfinite(sum))return false;*seconds=sum;return true;
}
static inline bool mulib_music_tempomap_tick(const mulib_music_tempo_point *p,size_t n,unsigned ppq,double seconds,uint64_t max_tick,uint64_t *tick){
    double end;if(!isfinite(seconds)||seconds<0||!mulib_music_tempomap_seconds(p,n,ppq,max_tick,&end)||end<seconds)return false;
    uint64_t lo=0,hi=max_tick;while(lo<hi){uint64_t mid=lo+(hi-lo)/2;double t;if(!mulib_music_tempomap_seconds(p,n,ppq,mid,&t))return false;if(t<seconds)lo=mid+1;else hi=mid;}*tick=lo;return true;
}
#ifdef __cplusplus
}
#endif
#endif
