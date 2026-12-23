/** @file mulib-vcsindex.h
 * @brief Git index v2/v3/v4 reader, v2 writer, checksum and extension framing.
 * Define MULIB_IMPL_VCSINDEX and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSINDEX_H
#define MULIB_VCSINDEX_H
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { uint32_t stat[10];mulib_vcsoid_t id;uint16_t flags,extended;const char *path;size_t path_length; } mulib_vcsindex_entry;
typedef int (*mulib_vcsindex_entry_fn)(void *,const mulib_vcsindex_entry *);
typedef int (*mulib_vcsindex_extension_fn)(void *,const char signature[4],const void *,size_t);
int mulib_vcsindex_read(const void *,size_t,unsigned,mulib_vcsindex_entry_fn,mulib_vcsindex_extension_fn,void *);
int mulib_vcsindex_encode(const mulib_vcsindex_entry *,size_t,unsigned,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSINDEX) && !defined(MULIB_VCSINDEX_IMPLEMENTED)
#define MULIB_VCSINDEX_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
static int mulib_vcsindex_strip_(const unsigned char *p,size_t n,size_t *pos,size_t *v){
    size_t x=0;unsigned b;do{if(*pos>=n||x>SIZE_MAX>>7)return 0;b=p[(*pos)++];x=(x<<7)|(b&127);if(b&128){if(x==SIZE_MAX)return 0;x++;}}while(b&128);*v=x;return 1;
}
int mulib_vcsindex_read(const void *data,size_t n,unsigned w,mulib_vcsindex_entry_fn visit,mulib_vcsindex_extension_fn ext,void *ctx){
    const unsigned char *p=data;mulib_vcsoid_t sum;mulib_buffer_t path={0};size_t pos=12,end;int ok=0;
    if(!p||!visit||(w!=20&&w!=32)||n<12+w||memcmp(p,"DIRC",4)||!mulib_vcsoid_hash(w,p,n-w,&sum)||memcmp(sum.bytes,p+n-w,w))return 0;
    unsigned ver=mv_be32(p+4);uint32_t count=mv_be32(p+8);end=n-w;if(ver<2||ver>4)return 0;
    for(uint32_t i=0;i<count;i++){
        size_t start=pos;mulib_vcsindex_entry e={0};
        if(end-pos<42+w)goto done;
        for(unsigned j=0;j<10;j++){e.stat[j]=mv_be32(p+pos);pos+=4;}
        e.id.length=w;memcpy(e.id.bytes,p+pos,w);pos+=w;e.flags=(uint16_t)((unsigned)p[pos]<<8|p[pos+1]);pos+=2;
        if(e.flags&0x4000){if(ver<3||end-pos<2)goto done;e.extended=(uint16_t)((unsigned)p[pos]<<8|p[pos+1]);pos+=2;}
        size_t keep=0;if(ver==4){size_t strip;if(!mulib_vcsindex_strip_(p,end,&pos,&strip)||strip>path.length)goto done;keep=path.length-strip;}
        const unsigned char *nul=memchr(p+pos,0,end-pos);if(!nul)goto done;size_t len=(size_t)(nul-p-pos);path.length=keep;
        if(!mulib_buffer_append(&path,p+pos,len)||!mv_byte(&path,0))goto done;
        path.length--;pos+=len+1;
        if(ver<4){size_t padding=(8-(pos-start)%8)%8;if(padding>end-pos)goto done;for(size_t j=0;j<padding;j++)if(p[pos+j])goto done;pos+=padding;}
        if((e.flags&0xfff)!=0xfff&&(e.flags&0xfff)!=path.length)goto done;
        e.path=(const char *)path.data;e.path_length=path.length;if(!visit(ctx,&e))goto done;
    }
    while(pos<end){if(end-pos<8)goto done;size_t len=mv_be32(p+pos+4);if(len>end-pos-8)goto done;
        if(ext){if(!ext(ctx,(const char *)p+pos,p+pos+8,len))goto done;}
        else if(p[pos]<'A'||p[pos]>'Z')goto done;
        pos+=8+len;
    }ok=1;
done:mulib_buffer_free(&path);return ok;
}
int mulib_vcsindex_encode(const mulib_vcsindex_entry *e,size_t n,unsigned w,mulib_buffer_t *out){
    mulib_buffer_t b={0};mulib_vcsoid_t sum;int ok=0;
    if(!out||(!e&&n)||n>UINT32_MAX||(w!=20&&w!=32))return 0;
    if(!mv_append(&b,"DIRC")||!mv_put32(&b,2)||!mv_put32(&b,(uint32_t)n))goto done;
    for(size_t i=0;i<n;i++){
        size_t start=b.length;unsigned stage=(e[i].flags>>12)&3;
        if(!e[i].path||!e[i].path_length||memchr(e[i].path,0,e[i].path_length)||e[i].id.length!=w||e[i].extended||(e[i].flags&0x4000))goto done;
        if(i){size_t m=e[i-1].path_length<e[i].path_length?e[i-1].path_length:e[i].path_length;int c=memcmp(e[i-1].path,e[i].path,m);
            if(c>0||(!c&&(e[i-1].path_length>e[i].path_length||(e[i-1].path_length==e[i].path_length&&((e[i-1].flags>>12)&3)>=stage))))goto done;}
        for(unsigned j=0;j<10;j++)if(!mv_put32(&b,e[i].stat[j]))goto done;
        unsigned flags=(e[i].flags&0xb000)|(unsigned)(e[i].path_length>4095?4095:e[i].path_length);
        if(!mulib_buffer_append(&b,e[i].id.bytes,w)||!mv_byte(&b,flags>>8)||!mv_byte(&b,flags)||!mulib_buffer_append(&b,e[i].path,e[i].path_length)||!mv_byte(&b,0))goto done;
        while((b.length-start)%8)if(!mv_byte(&b,0))goto done;
    }ok=mulib_vcsoid_hash(w,b.data,b.length,&sum)&&mulib_buffer_append(&b,sum.bytes,w);
done:return mv_finish(out,&b,ok);
}
#endif
