/** @file mulib-vcsmidx.h
 * @brief Read a Git multi-pack index v1 (un-chained), with sorted ID lookup and large offsets.
 * Define MULIB_IMPL_VCSMIDX and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSMIDX_H
#define MULIB_VCSMIDX_H
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { const unsigned char *data,*oids,*offsets,*large,*names; size_t length,count,large_count,names_length; unsigned width,packs; } mulib_vcsmidx_t;
int mulib_vcsmidx_open(const void *,size_t,mulib_vcsmidx_t *);
int mulib_vcsmidx_find(const mulib_vcsmidx_t *,const mulib_vcsoid_t *,uint32_t *pack,uint64_t *offset);
int mulib_vcsmidx_pack(const mulib_vcsmidx_t *,uint32_t,const char **name,size_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSMIDX) && !defined(MULIB_VCSMIDX_IMPLEMENTED)
#define MULIB_VCSMIDX_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcsmidx_open(const void *data,size_t n,mulib_vcsmidx_t *out){
    const unsigned char *p=data,*fan=NULL;size_t fn=0,on=0,nn=0;mulib_vcsoid_t hash;mulib_vcsmidx_t v={0};
    if(!p||!out||n<12||memcmp(p,"MIDX",4)||p[4]!=1||p[7])return 0;
    unsigned w=p[5]==1?20:p[5]==2?32:0,c=p[6];size_t table=12+12*((size_t)c+1);
    if(!w||n<table+w||!mulib_vcsoid_hash(w,p,n-w,&hash)||memcmp(hash.bytes,p+n-w,w)||mv_be32(p+12+12*c)||mv_be64(p+16+12*c)!=n-w)return 0;
    for(unsigned i=0;i<c;i++){
        const unsigned char *e=p+12+12*i;uint64_t a=mv_be64(e+4),z=mv_be64(e+16);
        if(a<table||z<a||z>n-w)return 0;
        size_t len=(size_t)(z-a);
        if(!memcmp(e,"OIDF",4)){fan=p+a;fn=len;}
        else if(!memcmp(e,"OIDL",4)){v.oids=p+a;on=len;}
        else if(!memcmp(e,"OOFF",4)){v.offsets=p+a;nn=len;}
        else if(!memcmp(e,"LOFF",4)){if(len%8)return 0;v.large=p+a;v.large_count=len/8;}
        else if(!memcmp(e,"PNAM",4)){v.names=p+a;v.names_length=len;}
    }
    if(!fan||fn!=1024||!v.oids||!v.offsets||!v.names)return 0;
    v.count=mv_be32(fan+1020);if(v.count>SIZE_MAX/w||on!=v.count*w||v.count>SIZE_MAX/8||nn!=v.count*8)return 0;
    v.packs=mv_be32(p+8);v.width=w;v.data=p;v.length=n;
    for(size_t i=0;i<v.count;i++){if(i&&memcmp(v.oids+(i-1)*w,v.oids+i*w,w)>=0)return 0;
        uint32_t pk=mv_be32(v.offsets+i*8),off=mv_be32(v.offsets+i*8+4);
        if(pk>=v.packs||(v.large&&(off&0x80000000u)&&(off&0x7fffffffu)>=v.large_count))return 0;}
    const char *name;size_t len;for(uint32_t i=0;i<v.packs;i++)if(!mulib_vcsmidx_pack(&v,i,&name,&len))return 0;
    *out=v;return 1;
}
int mulib_vcsmidx_pack(const mulib_vcsmidx_t *v,uint32_t i,const char **name,size_t *len){
    if(!v||!name||!len||i>=v->packs)return 0;
    size_t pos=0;for(uint32_t k=0;k<=i;k++){const unsigned char *p=v->names+pos,*q=memchr(p,0,v->names_length-pos);
        if(!q||q==p)return 0;
        if(k==i){*name=(const char *)p;*len=(size_t)(q-p);return 1;}pos+=(size_t)(q-p)+1;}return 0;
}
int mulib_vcsmidx_find(const mulib_vcsmidx_t *v,const mulib_vcsoid_t *id,uint32_t *pack,uint64_t *off){
    if(!v||!id||id->length!=v->width||!pack||!off)return 0;
    size_t lo=0,hi=v->count;while(lo<hi){size_t m=lo+(hi-lo)/2;int c=memcmp(v->oids+m*v->width,id->bytes,v->width);
        if(!c){*pack=mv_be32(v->offsets+m*8);uint32_t o=mv_be32(v->offsets+m*8+4);*off=v->large&&(o&0x80000000u)?mv_be64(v->large+(size_t)(o&0x7fffffffu)*8):o;return 1;}
        if(c<0)lo=m+1;else hi=m;}return 0;
}
#endif
