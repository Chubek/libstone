/* Minimum-cost augmenting flow on bounded residual graphs using Bellman-Ford.
 * Define MULIB_IMPL_MINCOSTFLOW in exactly one C translation unit.
 * See manual/mulib-mincostflow.md for scope and ownership.
 */
#ifndef MULIB_MINCOSTFLOW_H
#define MULIB_MINCOSTFLOW_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {size_t from,to,reverse;uint32_t cap;int32_t cost;} mulib_mincostflow_edge;
int mulib_mincostflow_augment(mulib_mincostflow_edge *e,size_t m,size_t n,size_t source,size_t sink,uint32_t limit,int64_t *dist,size_t *prev,uint32_t *sent,int64_t *cost);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_MINCOSTFLOW) && !defined(MULIB_MINCOSTFLOW_IMPLEMENTED)
#define MULIB_MINCOSTFLOW_IMPLEMENTED
int mulib_mincostflow_augment(mulib_mincostflow_edge *e,size_t m,size_t n,size_t source,size_t sink,uint32_t limit,int64_t *dist,size_t *prev,uint32_t *sent,int64_t *cost){
    if(!e||!dist||!prev||!sent||!cost||!limit||!n||source>=n||sink>=n||source==sink||n>INT32_MAX)return 0;
    for(size_t i=0;i<m;i++)if(e[i].from>=n||e[i].to>=n||e[i].reverse>=m||e[e[i].reverse].reverse!=i||e[e[i].reverse].from!=e[i].to||e[e[i].reverse].to!=e[i].from||(int64_t)e[e[i].reverse].cost!=-(int64_t)e[i].cost)return 0;
    for(size_t i=0;i<n;i++){
        dist[i]=INT64_MAX;
        prev[i]=m;
    }
    dist[source]=0;
    for(size_t pass=0;pass<n;pass++){
        int changed=0;
        for(size_t i=0;i<m;i++){
            if(!e[i].cap||dist[e[i].from]==INT64_MAX)continue;
            int64_t d=dist[e[i].from],c=e[i].cost;
            if((c>0&&d>INT64_MAX-c)||(c<0&&d<INT64_MIN-c))return 0;
            d+=c;
            if(d<dist[e[i].to]){
                dist[e[i].to]=d;
                prev[e[i].to]=i;
                changed=1;
            }
        }
        if(!changed)break;
        if(pass==n-1)return 0;
    }
    if(prev[sink]==m){
        *sent=0;
        *cost=0;
        return 1;
    }
    uint32_t f=limit;
    size_t v=sink,steps=0;
    while(v!=source){
        if(prev[v]>=m||++steps>n)return 0;
        mulib_mincostflow_edge *x=&e[prev[v]];
        if(x->cap<f)f=x->cap;
        v=x->from;
    }
    if((dist[sink]>0&&dist[sink]>INT64_MAX/(int64_t)f)||(dist[sink]<0&&dist[sink]<INT64_MIN/(int64_t)f))return 0;
    for(v=sink;v!=source;v=e[prev[v]].from)if(e[e[prev[v]].reverse].cap>UINT32_MAX-f)return 0;
    for(v=sink;v!=source;v=e[prev[v]].from){
        mulib_mincostflow_edge *x=&e[prev[v]];
        x->cap-=f;
        e[x->reverse].cap+=f;
    }
    *sent=f;
    *cost=dist[sink]*f;
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_MINCOSTFLOW_EXT_H
#define MULIB_MINCOSTFLOW_EXT_H
#include "detail/mulib-intellimart-core.h"
/* Solve up to limit, using scratch residual graph; do not mutate e on error. */
static inline int mulib_mincostflow_solve(mulib_mincostflow_edge *e,size_t m,size_t n,size_t source,size_t sink,uint32_t limit,mulib_mincostflow_edge *scratch,int64_t *dist,size_t *prev,uint32_t *sent,int64_t *cost) {
    if(!e||!scratch||scratch==e||!sent||!cost||!limit||m>SIZE_MAX/sizeof(*e))return 0;
    memcpy(scratch,e,m*sizeof(*e));uint32_t flow=0;int64_t sum=0;
    while(flow<limit){
        uint32_t f;int64_t c;
        if(!mulib_mincostflow_augment(scratch,m,n,source,sink,limit-flow,dist,prev,&f,&c))return 0;
        if(!f)break;
        if((c>0&&sum>INT64_MAX-c)||(c<0&&sum<INT64_MIN-c))return 0;
        flow+=f;sum+=c;
    }
    memcpy(e,scratch,m*sizeof(*e));*sent=flow;*cost=sum;return 1;
}
#endif /* MULIB_MINCOSTFLOW_EXT_H */
