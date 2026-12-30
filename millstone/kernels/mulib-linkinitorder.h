/** @file mulib-linkinitorder.h
 * @brief Deterministic iterative dependency-first ordering with cycle reporting.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_LINKINITORDER_H
#define MULIB_LINKINITORDER_H
#include "mulib-objgraph.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { size_t vertex, next_edge; } mulib_linkinitorder_frame;
/* Edges dependent -> prerequisite. DFS postorder, with input edge order as
 * tie breaker. Cycles are allowed and counted as back edges; members of a
 * cycle have no dependency-first ordering. Scratch arrays and output each n.
 * On malformed graph no array is modified. */
static inline int mulib_linkinitorder_plan(size_t n,const mulib_objedge *e,size_t ne,
    unsigned char *color,mulib_linkinitorder_frame *stack,size_t *out,size_t *cycles)
{
    size_t k=0, back=0;
    if((n&&(!color||!stack||!out))||(ne&&!e)||!cycles) return 0;
    for(size_t i=0;i<ne;++i) if(e[i].from>=n||e[i].to>=n) return 0;
    if(n) memset(color,0,n);
    for(size_t root=0;root<n;++root) {
        size_t depth=0;
        if(color[root]) continue;
        color[root]=1; stack[depth].vertex=root; stack[depth++].next_edge=0;
        while(depth) {
            mulib_linkinitorder_frame *f=&stack[depth-1];
            while(f->next_edge<ne && e[f->next_edge].from!=f->vertex) ++f->next_edge;
            if(f->next_edge==ne) {
                color[f->vertex]=2; out[k++]=f->vertex; --depth;
            } else {
                size_t to=e[f->next_edge++].to;
                if(color[to]==1) ++back;
                else if(!color[to]) {
                    color[to]=1; stack[depth].vertex=to; stack[depth++].next_edge=0;
                }
            }
        }
    }
    *cycles=back; return 1;
}

#ifdef __cplusplus
}
#endif
#endif
