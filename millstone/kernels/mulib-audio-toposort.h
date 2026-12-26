/* SPDX-License-Identifier: MIT
 * @file mulib-audio-toposort.h
 * Stable Kahn sorting of instantaneous dependencies; fails on cycle.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_TOPOSORT_H
#define MULIB_AUDIO_TOPOSORT_H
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
static inline bool mulib_audio_toposort(const mulib_audio_graph *g,size_t *order,size_t *degrees){
    for(size_t i=0;i<g->count;i++)degrees[i]=0;
    for(size_t i=0;i<g->edge_count;i++){mulib_audio_edge e=g->edges[i];if(e.source>=g->count||e.dest>=g->count)return false;if(!e.delay)++degrees[e.dest];}
    for(size_t i=0;i<g->count;i++){size_t j=0;while(j<g->count&&degrees[j])++j;if(j==g->count)return false;order[i]=j;degrees[j]=SIZE_MAX;for(size_t k=0;k<g->edge_count;k++)if(!g->edges[k].delay&&g->edges[k].source==j)--degrees[g->edges[k].dest];}
    return true;
}
#ifdef __cplusplus
}
#endif
#endif
