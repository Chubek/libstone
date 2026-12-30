/* Compute descendant reachability in a caller-indexed custody graph.
 * Define MULIB_IMPL_PROVENANCE in exactly one C translation unit.
 * See manual/mulib-provenance.md for scope and ownership.
 */
#ifndef MULIB_PROVENANCE_H
#define MULIB_PROVENANCE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {size_t parent,child;} mulib_provenance_edge;
int mulib_provenance_descendants(const mulib_provenance_edge *e,size_t m,size_t nodes,size_t start,uint8_t *marked);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PROVENANCE) && !defined(MULIB_PROVENANCE_IMPLEMENTED)
#define MULIB_PROVENANCE_IMPLEMENTED
int mulib_provenance_descendants(const mulib_provenance_edge *e,size_t m,size_t nodes,size_t start,uint8_t *marked) {
    if(!e||!marked||start>=nodes)return 0;
    for(size_t i=0;i<m;i++)if(e[i].parent>=nodes||e[i].child>=nodes)return 0;
    memset(marked,0,nodes);
    marked[start]=1;
    int changed;
    do{
        changed=0;
        for(size_t i=0;i<m;i++)if(marked[e[i].parent]&&!marked[e[i].child]){
            marked[e[i].child]=1;
            changed=1;
        }
    }
    while(changed);
    return 1;
}
#endif
