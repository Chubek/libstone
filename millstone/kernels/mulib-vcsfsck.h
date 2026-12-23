/** @file mulib-vcsfsck.h
 * @brief Verify object identity and basic object structure; visit tree dependencies.
 * Define MULIB_IMPL_VCSFSCK and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSFSCK_H
#define MULIB_VCSFSCK_H
#include "mulib-vcstree.h"
#include "mulib-vcstag.h"
#include "mulib-vcsodb.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_vcsfsck_edge_fn)(void *,const mulib_vcsoid_t *,unsigned expected_type);
int mulib_vcsfsck_object(const mulib_vcsoid_t *,unsigned,const void *,size_t,mulib_vcsfsck_edge_fn,void *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSFSCK) && !defined(MULIB_VCSFSCK_IMPLEMENTED)
#define MULIB_VCSFSCK_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
int mulib_vcsfsck_object(const mulib_vcsoid_t *id,unsigned type,const void *data,size_t n,mulib_vcsfsck_edge_fn edge,void *ctx){
    mulib_vcsoid_t actual;if(!id||!mulib_vcsobject_id(id->length,type,data,n,&actual)||!mulib_vcsoid_equal(id,&actual))return 0;
    if(type==MULIB_VCS_TREE){size_t pos=0;mulib_vcstree_entry e;while(pos<n){if(!mulib_vcstree_next(data,n,id->length,&pos,&e))return 0;unsigned t=e.mode==040000?MULIB_VCS_TREE:e.mode==0160000?MULIB_VCS_COMMIT:MULIB_VCS_BLOB;if(edge&&e.mode!=0160000&&!edge(ctx,&e.id,t))return 0;}return 1;}
    if(type==MULIB_VCS_TAG){mulib_vcstag_t t;return mulib_vcstag_parse(data,n,&t)&&t.object.length==id->length&&(!edge||edge(ctx,&t.object,t.type));}
    if(type==MULIB_VCS_COMMIT){const char *p=data;size_t pos=0;int tree=0;while(pos<n){const char *s=p+pos,*q=memchr(s,'\n',n-pos);if(!q)return 0;size_t z=(size_t)(q-s);pos+=z+1;if(!z)return tree;
            unsigned t=0;size_t prefix=0;if(z>5&&!memcmp(s,"tree ",5)){if(tree)return 0;tree=1;t=MULIB_VCS_TREE;prefix=5;}else if(z>7&&!memcmp(s,"parent ",7)){t=MULIB_VCS_COMMIT;prefix=7;}
            if(t){mulib_vcsoid_t ref;if(!mulib_vcsoid_parse(s+prefix,z-prefix,&ref)||ref.length!=id->length||(edge&&!edge(ctx,&ref,t)))return 0;}}return 0;}
    return type==MULIB_VCS_BLOB;
}
#endif
