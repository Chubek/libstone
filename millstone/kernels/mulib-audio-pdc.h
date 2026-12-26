/* SPDX-License-Identifier: MIT
 * @file mulib-audio-pdc.h
 * Longest-path latency propagation and per-edge compensation in instantaneous DAG.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PDC_H
#define MULIB_AUDIO_PDC_H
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
static inline bool mulib_audio_pdc(const mulib_audio_graph *g,const size_t *order,size_t *arrival,size_t *edge_compensation){
    for(size_t i=0;i<g->count;i++)arrival[i]=0;
    for(size_t i=0;i<g->count;i++){size_t v=order[i];if(v>=g->count)return false;size_t latest=0;for(size_t j=0;j<g->edge_count;j++){mulib_audio_edge e=g->edges[j];if(e.source>=g->count||e.dest>=g->count)return false;if(!e.delay&&e.dest==v&&arrival[e.source]>latest)latest=arrival[e.source];}if(g->nodes[v].latency>SIZE_MAX-latest)return false;arrival[v]=latest+g->nodes[v].latency;for(size_t j=0;j<g->edge_count;j++){mulib_audio_edge e=g->edges[j];if(e.dest==v)edge_compensation[j]=e.delay?0:latest-arrival[e.source];}}
    return true;
}
#ifdef __cplusplus
}
#endif
#endif
