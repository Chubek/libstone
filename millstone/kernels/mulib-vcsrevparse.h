/** @file mulib-vcsrevparse.h
 * @brief Resolve refs/full object IDs with parent and first-parent suffixes through callbacks.
 * Define MULIB_IMPL_VCSREVPARSE and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSREVPARSE_H
#define MULIB_VCSREVPARSE_H
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_vcsrevparse_lookup_fn)(void *,const char *,size_t,mulib_vcsoid_t *);
typedef int (*mulib_vcsrevparse_parent_fn)(void *,const mulib_vcsoid_t *,size_t,mulib_vcsoid_t *);
int mulib_vcsrevparse(const char *,size_t,mulib_vcsrevparse_lookup_fn,mulib_vcsrevparse_parent_fn,void *,mulib_vcsoid_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSREVPARSE) && !defined(MULIB_VCSREVPARSE_IMPLEMENTED)
#define MULIB_VCSREVPARSE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcsrevparse(const char *expr,size_t max,mulib_vcsrevparse_lookup_fn lookup,mulib_vcsrevparse_parent_fn parent,void *ctx,mulib_vcsoid_t *out){
    if(!expr||!lookup||!parent||!out)return 0;
    size_t n=strcspn(expr,"^~");mulib_vcsoid_t id;if(!n||!lookup(ctx,expr,n,&id))return 0;
    const char *p=expr+n;while(*p){char op=*p++;const char *s=p;while(*p>='0'&&*p<='9')p++;uint64_t k=1;
        if(p>s&&!mv_decimal((const unsigned char *)s,(size_t)(p-s),&k))return 0;
        if(*p&&*p!='^'&&*p!='~')return 0;
        if(op=='^'){if(!max||k>SIZE_MAX)return 0;max--;mulib_vcsoid_t next;if(!parent(ctx,&id,(size_t)k,&next))return 0;id=next;}
        else{if(k>max)return 0;max-=(size_t)k;while(k--){mulib_vcsoid_t next;if(!parent(ctx,&id,1,&next))return 0;id=next;}}
    }*out=id;return 1;
}
#endif
