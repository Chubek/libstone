/** @file mulib-vcsbitmap.h
 * @brief Git EWAH word stream decoder; uncompressed bitmap output in little byte bit order.
 * Define MULIB_IMPL_VCSBITMAP and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSBITMAP_H
#define MULIB_VCSBITMAP_H
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_vcsbitmap_ewah(const void *,size_t,size_t max_bits,size_t *consumed,size_t *bits,mulib_buffer_t *);
typedef struct { unsigned options,width;uint32_t count;const unsigned char *pack_checksum;size_t entries_offset; } mulib_vcsbitmap_t;
/* Validate BITM version 1 header and traverse four type bitmaps. */
int mulib_vcsbitmap_open(const void *,size_t,unsigned,size_t,mulib_vcsbitmap_t *);
int mulib_vcsbitmap_entry(const void *,size_t,size_t max_bits,size_t *,uint32_t *,unsigned *xor_offset,unsigned *flags,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSBITMAP) && !defined(MULIB_VCSBITMAP_IMPLEMENTED)
#define MULIB_VCSBITMAP_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcsbitmap_ewah(const void *data,size_t n,size_t max,size_t *consumed,size_t *bits,mulib_buffer_t *out){
    const unsigned char *p=data;mulib_buffer_t b={0};size_t written=0;int ok=0;
    if(!p||n<12||!consumed||!bits||!out)return 0;
    uint32_t nb=mv_be32(p),words=mv_be32(p+4);if(nb>max||!words||words>(n-12)/8||mv_be32(p+8+(size_t)words*8)>=words)return 0;
    size_t total=((size_t)nb+63)/64;
    for(size_t i=0;i<words;){
        uint64_t v=mv_be64(p+8+i++*8);size_t run=(size_t)((v>>1)&UINT32_MAX),lit=(size_t)(v>>33);
        if(run>total-written||lit>total-written-run||lit>words-i)goto done;
        unsigned char bytes[8];memset(bytes,v&1?255:0,8);
        for(size_t j=0;j<run;j++)if(!mulib_buffer_append(&b,bytes,8))goto done;
        for(size_t j=0;j<lit;j++){uint64_t w=mv_be64(p+8+(i++)*8);for(unsigned k=0;k<8;k++)bytes[k]=(unsigned char)(w>>(8*k));if(!mulib_buffer_append(&b,bytes,8))goto done;}
        written+=run+lit;
    }
    if(written!=total)goto done;
    b.length=((size_t)nb+7)/8;if(nb%8&&b.length)b.data[b.length-1]&=(unsigned char)((1u<<(nb%8))-1);
    ok=1;
done:ok=mv_finish(out,&b,ok);if(ok){*bits=nb;*consumed=12+(size_t)words*8;}return ok;
}

int mulib_vcsbitmap_open(const void *data,size_t n,unsigned w,size_t max,mulib_vcsbitmap_t *out){
    const unsigned char *p=data;if(!p||!out||(w!=20&&w!=32)||n<12+w||memcmp(p,"BITM",4)||p[4]||p[5]!=1)return 0;
    unsigned options=(unsigned)p[6]<<8|p[7];if(!(options&1))return 0;
    size_t pos=12+w;for(unsigned i=0;i<4;i++){size_t used,bits;mulib_buffer_t b={0};int ok=mulib_vcsbitmap_ewah(p+pos,n-pos,max,&used,&bits,&b);mulib_buffer_free(&b);if(!ok)return 0;pos+=used;}
    out->options=options;out->width=w;out->count=mv_be32(p+8);out->pack_checksum=p+12;out->entries_offset=pos;return 1;
}
int mulib_vcsbitmap_entry(const void *data,size_t n,size_t max,size_t *pos,uint32_t *commit,unsigned *xor_offset,unsigned *flags,mulib_buffer_t *out){
    const unsigned char *p=data;size_t used,bits;
    if(!p||!pos||*pos>n||n-*pos<6||!commit||!xor_offset||!flags||!out)return 0;
    size_t i=*pos;if(!mulib_vcsbitmap_ewah(p+i+6,n-i-6,max,&used,&bits,out))return 0;
    *commit=mv_be32(p+i);*xor_offset=p[i+4];*flags=p[i+5];*pos=i+6+used;return 1;
}
#endif
