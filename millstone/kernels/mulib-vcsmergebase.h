/** @file mulib-vcsmergebase.h
 * @brief Find best common ancestors of two commits by bounded graph reachability.
 * Define MULIB_IMPL_VCSMERGEBASE and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSMERGEBASE_H
#define MULIB_VCSMERGEBASE_H
#include "mulib-vcsrevwalk.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Emits all common ancestors that are not ancestors of another common ancestor. */
int mulib_vcsmergebase(const mulib_vcsoid_t *,const mulib_vcsoid_t *,size_t,size_t,mulib_vcsrevwalk_parents_fn,mulib_vcsrevwalk_visit_fn,void *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSMERGEBASE) && !defined(MULIB_VCSMERGEBASE_IMPLEMENTED)
#define MULIB_VCSMERGEBASE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
typedef struct {void *ctx;mulib_vcsrevwalk_parents_fn parents;mulib_vcsoid_t *ids;size_t n;const mulib_vcsoid_t *target;int found;} mulib_vcsmergebase_ctx_;
static size_t mulib_vcsmergebase_parents_(void *ctx,const mulib_vcsoid_t *id,mulib_vcsoid_t *p,size_t n){mulib_vcsmergebase_ctx_ *c=ctx;return c->parents(c->ctx,id,p,n);}
static int mulib_vcsmergebase_collect_(void *ctx,const mulib_vcsoid_t *id,size_t depth){mulib_vcsmergebase_ctx_ *c=ctx;(void)depth;c->ids[c->n++]=*id;return 1;}
static int mulib_vcsmergebase_find_(void *ctx,const mulib_vcsoid_t *id,size_t depth){mulib_vcsmergebase_ctx_ *c=ctx;if(depth&&mulib_vcsoid_equal(id,c->target))c->found=1;return 1;}
int mulib_vcsmergebase(const mulib_vcsoid_t *a,const mulib_vcsoid_t *b,size_t max,size_t mp,mulib_vcsrevwalk_parents_fn parent,mulib_vcsrevwalk_visit_fn visit,void *ctx){
    if(!a||!b||!max||max>SIZE_MAX/sizeof(mulib_vcsoid_t)||!parent||!visit)return 0;
    mulib_vcsoid_t *x=calloc(max,sizeof *x),*y=calloc(max,sizeof *y);int ok=0;
    if(!x||!y)goto done;
    mulib_vcsmergebase_ctx_ c={ctx,parent,x,0,NULL,0};
    if(!mulib_vcsrevwalk(a,1,max,mp,mulib_vcsmergebase_parents_,mulib_vcsmergebase_collect_,&c))goto done;
    size_t xn=c.n;c.ids=y;c.n=0;
    if(!mulib_vcsrevwalk(b,1,max,mp,mulib_vcsmergebase_parents_,mulib_vcsmergebase_collect_,&c))goto done;
    size_t n=0;for(size_t i=0;i<xn;i++)for(size_t j=0;j<c.n;j++)if(mulib_vcsoid_equal(x+i,y+j)){x[n++]=x[i];break;}
    for(size_t i=0;i<n;i++){int dominated=0;for(size_t j=0;j<n&&!dominated;j++)if(i!=j){c.found=0;c.target=x+i;if(!mulib_vcsrevwalk(x+j,1,max,mp,mulib_vcsmergebase_parents_,mulib_vcsmergebase_find_,&c))goto done;dominated=c.found;}
        if(!dominated&&!visit(ctx,x+i,0))goto done;}
    ok=1;
done:free(x);free(y);return ok;
}
#endif
