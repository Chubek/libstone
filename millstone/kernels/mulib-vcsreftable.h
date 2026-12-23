/** @file mulib-vcsreftable.h
 * @brief Reftable v1/v2 header and footer validation, block framing (record codecs separate).
 * Define MULIB_IMPL_VCSREFTABLE and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSREFTABLE_H
#define MULIB_VCSREFTABLE_H
#include "mulib-crc32.h"
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { unsigned version,width; uint32_t block_size; uint64_t min_update,max_update; size_t header_size,footer_offset; } mulib_vcsreftable_t;
int mulib_vcsreftable_open(const void *,size_t,mulib_vcsreftable_t *);
/* Block offsets point to the type byte. Log blocks are compressed and excluded. */
int mulib_vcsreftable_block(const void *,size_t,size_t,unsigned *type,size_t *length);
/* Read uncompressed ref records in one aligned block, including symbolic refs.
 * first block offset is header_size, its encoded length includes header_size.
 * Callback data is borrowed until callback returns. */
typedef int (*mulib_vcsreftable_ref_fn)(void *,const char *,size_t,uint64_t,unsigned,const mulib_vcsoid_t *,const mulib_vcsoid_t *,const char *,size_t);
int mulib_vcsreftable_refs(const void *,size_t,const mulib_vcsreftable_t *,size_t,mulib_vcsreftable_ref_fn,void *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSREFTABLE) && !defined(MULIB_VCSREFTABLE_IMPLEMENTED)
#define MULIB_VCSREFTABLE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcsreftable_open(const void *data,size_t n,mulib_vcsreftable_t *out){
    const unsigned char *p=data;mulib_vcsreftable_t v={0};
    if(!p||!out||n<68||memcmp(p,"REFT",4)||(p[4]!=1&&p[4]!=2))return 0;
    v.version=p[4];v.header_size=v.version==1?24:28;size_t footer=v.header_size+44;
    if(n<v.header_size+footer)return 0;
    v.footer_offset=n-footer;v.block_size=(uint32_t)p[5]<<16|(uint32_t)p[6]<<8|p[7];v.min_update=mv_be64(p+8);v.max_update=mv_be64(p+16);
    v.width=v.version==1||!memcmp(p+24,"sha1",4)?20:!memcmp(p+24,"s256",4)?32:0;
    if(!v.width||v.min_update>v.max_update||memcmp(p,p+v.footer_offset,v.header_size)||mv_be32(p+n-4)!=mulib_crc32(p+v.footer_offset,footer-4))return 0;
    *out=v;return 1;
}
int mulib_vcsreftable_block(const void *data,size_t n,size_t pos,unsigned *type,size_t *length){
    const unsigned char *p=data;if(!p||!type||!length||pos>n||n-pos<4)return 0;
    unsigned t=p[pos];size_t z=(size_t)p[pos+1]<<16|(size_t)p[pos+2]<<8|p[pos+3];
    if((t!='r'&&t!='o'&&t!='i')||z<4||z>n-pos)return 0;
    *type=t;*length=z;return 1;
}

static int mulib_vcsreftable_var_(const unsigned char *p,size_t limit,size_t *pos,uint64_t *out){
    uint64_t v=0;unsigned b;do{if(*pos>=limit||v>UINT64_MAX>>7)return 0;b=p[(*pos)++];v=(v<<7)|(b&127);if(b&128){if(v==UINT64_MAX)return 0;v++;}}while(b&128);*out=v;return 1;
}
int mulib_vcsreftable_refs(const void *data,size_t n,const mulib_vcsreftable_t *v,size_t off,mulib_vcsreftable_ref_fn visit,void *ctx){
    const unsigned char *p=data;mulib_buffer_t key={0};int ok=0;
    if(!p||!v||!visit||v->footer_offset>n||off>v->footer_offset||v->footer_offset-off<4||p[off]!='r'||(v->width!=20&&v->width!=32))return 0;
    size_t base=off==v->header_size?0:off;
    size_t size=(size_t)p[off+1]<<16|(size_t)p[off+2]<<8|p[off+3];
    if(size>v->footer_offset-base||base+size<off+6)return 0;
    size_t end=base+size;unsigned restarts=(unsigned)p[end-2]<<8|p[end-1];
    if(!restarts||(size_t)restarts>(end-off-6)/3)return 0;
    size_t stop=end-2-3*(size_t)restarts,pos=off+4;
    for(unsigned i=0;i<restarts;i++){const unsigned char *r=p+stop+3*i;size_t a=(size_t)r[0]<<16|(size_t)r[1]<<8|r[2];if(a<off+4-base||a>=stop-base)return 0;}
    while(pos<stop){
        uint64_t prefix,suffix,update;mulib_vcsoid_t id={{0},v->width},peeled={{0},v->width};
        const char *target=NULL;size_t tl=0;
        if(!mulib_vcsreftable_var_(p,stop,&pos,&prefix)||!mulib_vcsreftable_var_(p,stop,&pos,&suffix)||prefix>key.length||(suffix>>3)>stop-pos)goto done;
        unsigned type=(unsigned)(suffix&7);size_t len=(size_t)(suffix>>3);key.length=(size_t)prefix;
        if(!mulib_buffer_append(&key,p+pos,len)||!key.length||memchr(key.data,0,key.length))goto done;
        pos+=len;
        if(!mulib_vcsreftable_var_(p,stop,&pos,&update)||update>v->max_update-v->min_update)goto done;
        if(type==1||type==2){size_t need=v->width*(type==2?2:1);if(need>stop-pos)goto done;memcpy(id.bytes,p+pos,v->width);pos+=v->width;if(type==2){memcpy(peeled.bytes,p+pos,v->width);pos+=v->width;}}
        else if(type==3){uint64_t t;if(!mulib_vcsreftable_var_(p,stop,&pos,&t)||t>stop-pos||!t)goto done;target=(const char *)p+pos;tl=(size_t)t;pos+=tl;}
        else if(type!=0)goto done;
        if(!visit(ctx,(const char *)key.data,key.length,v->min_update+update,type,type==1||type==2?&id:NULL,type==2?&peeled:NULL,target,tl))goto done;
    }ok=pos==stop;
done:mulib_buffer_free(&key);return ok;
}
#endif
