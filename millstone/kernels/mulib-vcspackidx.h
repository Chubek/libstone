/** @file mulib-vcspackidx.h
 * @brief Git pack index v2 read/write, fanout, CRC and 64-bit offset lookup.
 * Define MULIB_IMPL_VCSPACKIDX and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSPACKIDX_H
#define MULIB_VCSPACKIDX_H
#include "mulib-vcsoid.h"
#include "mulib-crc32.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { mulib_vcsoid_t id; uint32_t crc; uint64_t offset; } mulib_vcspackidx_entry;
typedef struct { const unsigned char *data; size_t length,count,large; unsigned width; } mulib_vcspackidx_t;
int mulib_vcspackidx_open(const void *,size_t,unsigned,mulib_vcspackidx_t *);
int mulib_vcspackidx_get(const mulib_vcspackidx_t *,size_t,mulib_vcspackidx_entry *);
int mulib_vcspackidx_find(const mulib_vcspackidx_t *,const mulib_vcsoid_t *,mulib_vcspackidx_entry *);
int mulib_vcspackidx_encode(const mulib_vcspackidx_entry *,size_t,const mulib_vcsoid_t *pack_hash,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSPACKIDX) && !defined(MULIB_VCSPACKIDX_IMPLEMENTED)
#define MULIB_VCSPACKIDX_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcspackidx_open(const void *data,size_t n,unsigned w,mulib_vcspackidx_t *out){
    const unsigned char *p=data;mulib_vcsoid_t id;size_t count,base,large;uint32_t prev=0;
    if(!p||!out||(w!=20&&w!=32)||n<1032+2*w||memcmp(p,"\377tOc",4)||mv_be32(p+4)!=2)return 0;
    for(size_t i=0;i<256;i++){uint32_t v=mv_be32(p+8+4*i);if(v<prev)return 0;prev=v;}
    count=prev;if(count>(n-1032-2*w)/(w+8))return 0;
    base=1032+count*(w+8);if((n-base-2*w)%8)return 0;large=(n-base-2*w)/8;
    if(!mulib_vcsoid_hash(w,p,n-w,&id)||memcmp(id.bytes,p+n-w,w))return 0;
    uint32_t fan[256]={0};for(size_t i=0;i<count;i++){
        const unsigned char *oid=p+1032+i*w;if(i&&memcmp(oid-w,oid,w)>=0)return 0;
        fan[*oid]++;uint32_t o=mv_be32(p+1032+count*(w+4)+i*4);if((o&0x80000000u)&&(o&0x7fffffffu)>=large)return 0;
    }
    prev=0;for(size_t i=0;i<256;i++){prev+=fan[i];if(prev!=mv_be32(p+8+i*4))return 0;}
    out->data=p;out->length=n;out->width=w;out->count=count;out->large=large;return 1;
}
int mulib_vcspackidx_get(const mulib_vcspackidx_t *idx,size_t i,mulib_vcspackidx_entry *out){
    if(!idx||!out||i>=idx->count)return 0;
    size_t c=idx->count;unsigned w=idx->width;const unsigned char *p=idx->data;
    memset(out,0,sizeof *out);out->id.length=w;memcpy(out->id.bytes,p+1032+i*w,w);
    out->crc=mv_be32(p+1032+c*w+i*4);uint32_t o=mv_be32(p+1032+c*(w+4)+i*4);
    out->offset=o&0x80000000u?mv_be64(p+1032+c*(w+8)+(size_t)(o&0x7fffffffu)*8):o;return 1;
}
int mulib_vcspackidx_find(const mulib_vcspackidx_t *idx,const mulib_vcsoid_t *id,mulib_vcspackidx_entry *out){
    if(!idx||!id||idx->width!=id->length)return 0;
    size_t lo=0,hi=idx->count;while(lo<hi){size_t m=lo+(hi-lo)/2;int c=memcmp(idx->data+1032+m*idx->width,id->bytes,id->length);
        if(!c)return mulib_vcspackidx_get(idx,m,out);
        if(c<0)lo=m+1;else hi=m;}return 0;
}
int mulib_vcspackidx_encode(const mulib_vcspackidx_entry *e,size_t n,const mulib_vcsoid_t *pack,mulib_buffer_t *out){
    mulib_buffer_t b={0},large={0};uint32_t fan[256]={0},total=0;mulib_vcsoid_t hash;int ok=0;
    if(!out||!pack||(pack->length!=20&&pack->length!=32)||(!e&&n)||n>UINT32_MAX)return 0;
    unsigned w=pack->length;for(size_t i=0;i<n;i++){if(e[i].id.length!=w||(i&&memcmp(e[i-1].id.bytes,e[i].id.bytes,w)>=0))return 0;fan[e[i].id.bytes[0]]++;}
    if(!mulib_buffer_append(&b,"\377tOc",4)||!mv_put32(&b,2))goto done;
    for(size_t i=0;i<256;i++){total+=fan[i];if(!mv_put32(&b,total))goto done;}
    for(size_t i=0;i<n;i++)if(!mulib_buffer_append(&b,e[i].id.bytes,w))goto done;
    for(size_t i=0;i<n;i++)if(!mv_put32(&b,e[i].crc))goto done;
    for(size_t i=0;i<n;i++){uint64_t o=e[i].offset;if(o>=0x80000000u){if(large.length/8>=0x80000000u||!mv_put32(&b,(uint32_t)(large.length/8)|0x80000000u)||!mv_put64(&large,o))goto done;}else if(!mv_put32(&b,(uint32_t)o))goto done;}
    ok=mulib_buffer_append(&b,large.data,large.length)&&mulib_buffer_append(&b,pack->bytes,w)&&mulib_vcsoid_hash(w,b.data,b.length,&hash)&&mulib_buffer_append(&b,hash.bytes,w);
done:mulib_buffer_free(&large);return mv_finish(out,&b,ok);
}
#endif
