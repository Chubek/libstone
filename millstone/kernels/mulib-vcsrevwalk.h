/** @file mulib-vcsrevwalk.h
 * @brief Bounded breadth-first commit walk with duplicate suppression.
 * Define MULIB_IMPL_VCSREVWALK and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSREVWALK_H
#define MULIB_VCSREVWALK_H
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* parents returns count, or SIZE_MAX on error, in caller-provided capacity. */
typedef size_t (*mulib_vcsrevwalk_parents_fn)(void *,const mulib_vcsoid_t *,mulib_vcsoid_t *,size_t);
typedef int (*mulib_vcsrevwalk_visit_fn)(void *,const mulib_vcsoid_t *,size_t depth);
int mulib_vcsrevwalk(const mulib_vcsoid_t *,size_t,size_t max_commits,size_t max_parents,mulib_vcsrevwalk_parents_fn,mulib_vcsrevwalk_visit_fn,void *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSREVWALK) && !defined(MULIB_VCSREVWALK_IMPLEMENTED)
#define MULIB_VCSREVWALK_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
typedef struct {mulib_vcsoid_t id;size_t depth;} mulib_vcsrevwalk_item_;
int mulib_vcsrevwalk(const mulib_vcsoid_t *roots,size_t n,size_t max,size_t mp,mulib_vcsrevwalk_parents_fn parents,mulib_vcsrevwalk_visit_fn visit,void *ctx){
    if((!roots&&n)||!parents||!visit||n>max||max>SIZE_MAX/sizeof(mulib_vcsrevwalk_item_)||mp>SIZE_MAX/sizeof(mulib_vcsoid_t))return 0;
    mulib_vcsrevwalk_item_ *q=calloc(max?max:1,sizeof *q);mulib_vcsoid_t *p=calloc(mp?mp:1,sizeof *p);size_t count=0;int ok=0;
    if(!q||!p)goto done;
    for(size_t i=0;i<n;i++){if(roots[i].length!=20&&roots[i].length!=32)goto done;size_t j=0;while(j<count&&!mulib_vcsoid_equal(&q[j].id,roots+i))j++;if(j==count)q[count++].id=roots[i];}
    for(size_t i=0;i<count;i++){if(!visit(ctx,&q[i].id,q[i].depth))goto done;
        size_t k=parents(ctx,&q[i].id,p,mp);if(k>mp)goto done;for(size_t j=0;j<k;j++){if(p[j].length!=q[i].id.length)goto done;size_t z=0;while(z<count&&!mulib_vcsoid_equal(&q[z].id,p+j))z++;if(z==count){if(count==max)goto done;q[count].id=p[j];q[count++].depth=q[i].depth+1;}}}
    ok=1;
done:free(q);free(p);return ok;
}
#endif
