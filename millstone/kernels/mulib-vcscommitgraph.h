/** @file mulib-vcscommitgraph.h
 * @brief Read single-file commit graph v1, OID lookup and parent/tree/generation fields.
 * Define MULIB_IMPL_VCSCOMMITGRAPH and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSCOMMITGRAPH_H
#define MULIB_VCSCOMMITGRAPH_H
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { const unsigned char *oids,*commits,*edges;size_t count,edge_count;unsigned width;} mulib_vcscommitgraph_t;
typedef struct {mulib_vcsoid_t tree;uint32_t parent1,parent2,generation;uint64_t timestamp;} mulib_vcscommitgraph_entry;
int mulib_vcscommitgraph_open(const void *,size_t,mulib_vcscommitgraph_t *);
int mulib_vcscommitgraph_find(const mulib_vcscommitgraph_t *,const mulib_vcsoid_t *,size_t *);
int mulib_vcscommitgraph_get(const mulib_vcscommitgraph_t *,size_t,mulib_vcscommitgraph_entry *);
/* Resolve parent positions, including octopus EDGE chains. Caller supplies capacity. */
int mulib_vcscommitgraph_parents(const mulib_vcscommitgraph_t *,size_t,uint32_t *,size_t,size_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSCOMMITGRAPH) && !defined(MULIB_VCSCOMMITGRAPH_IMPLEMENTED)
#define MULIB_VCSCOMMITGRAPH_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcscommitgraph_open(const void *data,size_t n,mulib_vcscommitgraph_t *out){
    const unsigned char *p=data,*fan=NULL;size_t cn=0,on=0;mulib_vcsoid_t hash;mulib_vcscommitgraph_t v={0};
    if(!p||!out||n<8||memcmp(p,"CGPH",4)||p[4]!=1||p[7])return 0;
    unsigned w=p[5]==1?20:p[5]==2?32:0,c=p[6];size_t table=8+12*((size_t)c+1);
    if(!w||n<table+w||!mulib_vcsoid_hash(w,p,n-w,&hash)||memcmp(hash.bytes,p+n-w,w)||mv_be32(p+8+12*c)||mv_be64(p+12+12*c)!=n-w)return 0;
    for(unsigned i=0;i<c;i++){const unsigned char *e=p+8+12*i;uint64_t a=mv_be64(e+4),z=mv_be64(e+16);if(a<table||z<a||z>n-w)return 0;size_t len=(size_t)(z-a);
        if(!memcmp(e,"OIDF",4)){if(len!=1024)return 0;fan=p+a;}
        else if(!memcmp(e,"OIDL",4)){v.oids=p+a;on=len;}
        else if(!memcmp(e,"CDAT",4)){v.commits=p+a;cn=len;}
        else if(!memcmp(e,"EDGE",4)){if(len%4)return 0;v.edges=p+a;v.edge_count=len/4;}}
    if(!fan||!v.oids||!v.commits)return 0;
    v.width=w;v.count=mv_be32(fan+1020);if(v.count>SIZE_MAX/(w+16)||on!=v.count*w||cn!=v.count*(w+16))return 0;
    for(size_t i=1;i<v.count;i++)if(memcmp(v.oids+(i-1)*w,v.oids+i*w,w)>=0)return 0;
    *out=v;return 1;
}
int mulib_vcscommitgraph_find(const mulib_vcscommitgraph_t *v,const mulib_vcsoid_t *id,size_t *out){
    if(!v||!id||id->length!=v->width||!out)return 0;
    size_t lo=0,hi=v->count;while(lo<hi){size_t m=lo+(hi-lo)/2;int c=memcmp(v->oids+m*v->width,id->bytes,v->width);if(!c){*out=m;return 1;}if(c<0)lo=m+1;else hi=m;}return 0;
}
int mulib_vcscommitgraph_get(const mulib_vcscommitgraph_t *v,size_t i,mulib_vcscommitgraph_entry *out){
    if(!v||!out||i>=v->count)return 0;
    const unsigned char *p=v->commits+i*(v->width+16);memset(out,0,sizeof *out);out->tree.length=v->width;memcpy(out->tree.bytes,p,v->width);p+=v->width;
    out->parent1=mv_be32(p);out->parent2=mv_be32(p+4);uint32_t x=mv_be32(p+8);out->generation=x>>2;out->timestamp=(uint64_t)(x&3)<<32|mv_be32(p+12);return 1;
}

int mulib_vcscommitgraph_parents(const mulib_vcscommitgraph_t *v,size_t i,uint32_t *out,size_t cap,size_t *count){
    mulib_vcscommitgraph_entry e;size_t n=0;if(!count||(!out&&cap)||!mulib_vcscommitgraph_get(v,i,&e))return 0;
    if(e.parent1==0x70000000u){if(e.parent2!=0x70000000u)return 0;*count=0;return 1;}
    if(e.parent1>=v->count||!cap)return 0;
    out[n++]=e.parent1;
    if(e.parent2!=0x70000000u){
        if(e.parent2&0x80000000u){size_t pos=e.parent2&0x7fffffffu;for(;;){if(pos>=v->edge_count||n>=cap)return 0;uint32_t raw=mv_be32(v->edges+4*pos++),parent=raw&0x7fffffffu;if(parent>=v->count)return 0;out[n++]=parent;if(raw&0x80000000u)break;}}
        else{if(e.parent2>=v->count||n>=cap)return 0;out[n++]=e.parent2;}
    }*count=n;return 1;
}
#endif
