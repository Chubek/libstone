/** @file mulib-vcspackedrefs.h
 * @brief Read packed-refs (including peeled lines) through a callback or lookup.
 * Define MULIB_IMPL_VCSPACKEDREFS and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSPACKEDREFS_H
#define MULIB_VCSPACKEDREFS_H
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_vcspackedrefs_visit_fn)(void *,const mulib_vcsoid_t *,const char *,size_t,const mulib_vcsoid_t *);
int mulib_vcspackedrefs_visit(const void *,size_t,mulib_vcspackedrefs_visit_fn,void *);
int mulib_vcspackedrefs_find(const void *,size_t,const char *,mulib_vcsoid_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSPACKEDREFS) && !defined(MULIB_VCSPACKEDREFS_IMPLEMENTED)
#define MULIB_VCSPACKEDREFS_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
int mulib_vcspackedrefs_visit(const void *data,size_t n,mulib_vcspackedrefs_visit_fn visit,void *ctx){
    const char *p=data;if((!p&&n)||!visit)return 0;
    size_t pos=0;
    while(pos<n){const char *s=p+pos,*q=memchr(s,'\n',n-pos);size_t k=q?(size_t)(q-s):n-pos;pos+=k+(q!=NULL);
        if(!k||s[0]=='#')continue;
        const char *space=memchr(s,' ',k);mulib_vcsoid_t id,peeled;int has=0;
        if(!space||!mulib_vcsoid_parse(s,(size_t)(space-s),&id)||space+1==s+k||memchr(space+1,0,(size_t)(s+k-space-1)))return 0;
        if(pos<n&&p[pos]=='^'){const char *r=memchr(p+pos,'\n',n-pos);size_t z=r?(size_t)(r-p-pos):n-pos;
            if(z<2||!mulib_vcsoid_parse(p+pos+1,z-1,&peeled)||peeled.length!=id.length)return 0;
            pos+=z+(r!=NULL);has=1;}
        if(!visit(ctx,&id,space+1,(size_t)(s+k-space-1),has?&peeled:NULL))return 0;
    }return 1;
}
typedef struct { const char *name;mulib_vcsoid_t id;int found; } mulib_vcspackedrefs_search_;
static int mulib_vcspackedrefs_cb_(void *ctx,const mulib_vcsoid_t *id,const char *s,size_t n,const mulib_vcsoid_t *peeled){
    mulib_vcspackedrefs_search_ *v=ctx;(void)peeled;if(strlen(v->name)==n&&!memcmp(s,v->name,n)){v->id=*id;v->found=1;}return 1;
}
int mulib_vcspackedrefs_find(const void *p,size_t n,const char *name,mulib_vcsoid_t *out){
    if(!name||!out)return 0;
    mulib_vcspackedrefs_search_ s={0};s.name=name;
    if(!mulib_vcspackedrefs_visit(p,n,mulib_vcspackedrefs_cb_,&s)||!s.found)return 0;
    *out=s.id;return 1;
}
#endif
