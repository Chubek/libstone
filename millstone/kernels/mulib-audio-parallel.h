/* SPDX-License-Identifier: MIT
 * @file mulib-audio-parallel.h
 * Dependency levels for executing independent DAG nodes; caller supplies RT worker dispatch.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PARALLEL_H
#define MULIB_AUDIO_PARALLEL_H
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
static inline bool mulib_audio_parallel_levels(const mulib_audio_graph *g,const size_t *order,size_t *level,size_t *levels){
    size_t max=0;for(size_t i=0;i<g->count;i++)level[i]=0;
    for(size_t i=0;i<g->count;i++){size_t v=order[i];if(v>=g->count)return false;for(size_t j=0;j<g->edge_count;j++){mulib_audio_edge e=g->edges[j];if(e.source>=g->count||e.dest>=g->count)return false;if(!e.delay&&e.dest==v&&level[e.source]+1>level[v])level[v]=level[e.source]+1;}if(level[v]+1>max)max=level[v]+1;}*levels=max;return true;
}
#ifdef __cplusplus
}
#endif
#endif
