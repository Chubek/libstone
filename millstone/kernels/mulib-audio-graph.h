/* SPDX-License-Identifier: MIT
 * @file mulib-audio-graph.h
 * Caller-backed graph of node-indexed connections; delayed edges break instantaneous dependencies.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_GRAPH_H
#define MULIB_AUDIO_GRAPH_H
#include "mulib-audio-node.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{size_t source,src_port,dest,dst_port;size_t delay;}mulib_audio_edge;
typedef struct{mulib_audio_node *nodes;size_t count;mulib_audio_edge *edges;size_t edge_count,edge_cap;}mulib_audio_graph;
static inline bool mulib_audio_graph_connect(mulib_audio_graph *g,mulib_audio_edge e){
    if(e.source>=g->count||e.dest>=g->count||e.src_port>=g->nodes[e.source].port_count||e.dst_port>=g->nodes[e.dest].port_count||g->edge_count>=g->edge_cap||(!e.delay&&e.source==e.dest))return false;
    if(!mulib_audio_node_port_compatible(g->nodes[e.source].ports+e.src_port,g->nodes[e.dest].ports+e.dst_port))return false;
    for(size_t i=0;i<g->edge_count;i++){mulib_audio_edge a=g->edges[i];if(a.source==e.source&&a.src_port==e.src_port&&a.dest==e.dest&&a.dst_port==e.dst_port)return false;}
    g->edges[g->edge_count++]=e;return true;
}
static inline bool mulib_audio_graph_disconnect(mulib_audio_graph *g,size_t edge){
    if(edge>=g->edge_count)return false;
    --g->edge_count;memmove(g->edges+edge,g->edges+edge+1,(g->edge_count-edge)*sizeof(*g->edges));return true;
}
#ifdef __cplusplus
}
#endif
#endif
