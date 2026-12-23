/** @file mulib-vcscachetree.h
 * @brief Parse TREE index extension preorder nodes and invalidated entries.
 * Define MULIB_IMPL_VCSCACHETREE and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSCACHETREE_H
#define MULIB_VCSCACHETREE_H
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { const char *path;size_t path_length;int64_t entries;uint64_t subtrees;mulib_vcsoid_t id; } mulib_vcscachetree_node;
int mulib_vcscachetree_next(const void *,size_t,unsigned,size_t *,mulib_vcscachetree_node *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSCACHETREE) && !defined(MULIB_VCSCACHETREE_IMPLEMENTED)
#define MULIB_VCSCACHETREE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcscachetree_next(const void *data,size_t n,unsigned w,size_t *pos,mulib_vcscachetree_node *out){
    const unsigned char *p=data,*nul,*space,*lf;mulib_vcscachetree_node v={0};uint64_t entries=0;
    if(!p||!pos||*pos>=n||!out||(w!=20&&w!=32)||!(nul=memchr(p+*pos,0,n-*pos))||!(lf=memchr(nul+1,'\n',n-(size_t)(nul+1-p)))||!(space=memchr(nul+1,' ',(size_t)(lf-nul-1))))return 0;
    int invalid=space-nul==3&&!memcmp(nul+1,"-1",2);
    if((!invalid&&(!mv_decimal(nul+1,(size_t)(space-nul-1),&entries)||entries>INT64_MAX))||!mv_decimal(space+1,(size_t)(lf-space-1),&v.subtrees))return 0;
    size_t end=(size_t)(lf+1-p);v.path=(const char *)p+*pos;v.path_length=(size_t)(nul-p-*pos);v.entries=invalid?-1:(int64_t)entries;
    if(!invalid){if(n-end<w)return 0;v.id.length=w;memcpy(v.id.bytes,p+end,w);end+=w;}
    *pos=end;*out=v;return 1;
}
#endif
