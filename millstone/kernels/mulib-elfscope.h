/** @file mulib-elfscope.h
 * @brief Build ordered breadth-first lookup scopes for ELF dependency graphs.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ELFSCOPE_H
#define MULIB_ELFSCOPE_H
#include "mulib-objgraph.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Edges dependent -> dependency in DT_NEEDED order. Roots are considered
 * in supplied order. Caller provides n entries in scope and n mark bytes.
 * Handles duplicate roots, diamond dependencies and cycles. */
static inline int mulib_elfscope_bfs(size_t n,const mulib_objedge *e,size_t ne,
    const size_t *roots,size_t nr,unsigned char *seen,size_t *scope,size_t *count)
{
    size_t used=0;
    if((n&&(!seen||!scope))||(ne&&!e)||(nr&&!roots)||!count) return 0;
    for(size_t i=0;i<ne;++i) if(e[i].from>=n||e[i].to>=n) return 0;
    for(size_t i=0;i<nr;++i) if(roots[i]>=n) return 0;
    if(n) memset(seen,0,n);
    for(size_t i=0;i<nr;++i) if(!seen[roots[i]]) {
        seen[roots[i]]=1; scope[used++]=roots[i];
    }
    for(size_t i=0;i<used;++i)
        for(size_t j=0;j<ne;++j) if(e[j].from==scope[i]&&!seen[e[j].to]) {
            seen[e[j].to]=1; scope[used++]=e[j].to;
        }
    *count=used; return 1;
}

#ifdef __cplusplus
}
#endif
#endif
