/* SPDX-License-Identifier: MIT
 * @file mulib-audio-liveness.h
 * Compute last consumers and greedy reusable slot assignment in topological order.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_LIVENESS_H
#define MULIB_AUDIO_LIVENESS_H
#include "mulib-audio-graph.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
static inline bool mulib_audio_liveness(const mulib_audio_graph *g,const size_t *order,size_t *position,size_t *last,size_t *slot,size_t *slot_end,size_t *slot_count){
    for(size_t i=0;i<g->count;i++){if(order[i]>=g->count)return false;position[order[i]]=i;last[order[i]]=i;}
    for(size_t i=0;i<g->edge_count;i++){mulib_audio_edge e=g->edges[i];if(e.source>=g->count||e.dest>=g->count)return false;size_t end=e.delay?g->count:position[e.dest];if(end>last[e.source])last[e.source]=end;}
    size_t n=0;for(size_t i=0;i<g->count;i++){size_t j=0;while(j<n&&slot_end[j]>=i)++j;if(j==n)++n;slot[order[i]]=j;slot_end[j]=last[order[i]];}*slot_count=n;return true;
}
#ifdef __cplusplus
}
#endif
#endif
