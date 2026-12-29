/** @file mulib-cdr.h
 * @brief OMG DDS Plain CDR (XCDR1) primitive serialization with RTPS
 * encapsulation, endian selection and natural alignment relative to body.
 * No parameter-list CDR, XCDR2, wchar/wstring or schema generation.
 */
#ifndef MULIB_CDR_H
#define MULIB_CDR_H
#include "mulib-schemawire.h"
typedef struct mulib_cdr_reader { mulib_schemawire_reader_t body; int big; } mulib_cdr_reader_t;
typedef struct mulib_cdr_writer { mulib_schemawire_writer_t body; int big; } mulib_cdr_writer_t;
/** Plain CDR BE=0x0000, LE=0x0001. Reject nonzero options. */
static inline int mulib_cdr_open(const void *p,size_t n,mulib_cdr_reader_t *out)
{
    const unsigned char *s=(const unsigned char *)p;
    if (!out || !s || n<4 || s[0] || s[1]>1 || s[2] || s[3]) return 0;
    mulib_cdr_reader_t c={{s+4,n-4,0},!s[1]}; *out=c; return 1;
}
static inline int mulib_cdr_begin(void *p,size_t n,int big,mulib_cdr_writer_t *out)
{
    unsigned char *s=(unsigned char *)p;
    if (!out || !s || n<4) return 0;
    s[0]=s[2]=s[3]=0; s[1]=(unsigned char)(big?0:1);
    mulib_cdr_writer_t c={{s+4,n-4,0},!!big}; *out=c; return 1;
}
static inline size_t mulib_cdr_encoded_size(const mulib_cdr_writer_t *w)
{ return w&&w->body.offset<=w->body.capacity&&w->body.offset<=SIZE_MAX-4 ? w->body.offset+4 : 0; }
static inline int mulib_cdr_width_(unsigned width)
{ return width==1||width==2||width==4||width==8; }
static inline size_t mulib_cdr_padding_(size_t offset,unsigned width)
{ return ((size_t)0-offset)&(width-1); }
static inline int mulib_cdr_uint_read(mulib_cdr_reader_t *r,unsigned width,uint64_t *v)
{
    if (!r || !v || !mulib_cdr_width_(width)) return 0;
    mulib_schemawire_reader_t c=r->body; size_t pad=mulib_cdr_padding_(c.offset,width);
    if (!mulib_schemawire_can_read(&c,pad+width)) return 0;
    c.offset+=pad;
    if (!mulib_schemawire_uint_read(&c,width,r->big,v)) return 0;
    r->body=c; return 1;
}
static inline int mulib_cdr_uint_write(mulib_cdr_writer_t *w,unsigned width,uint64_t v)
{
    if (!w || !mulib_cdr_width_(width) || (width<8&&v>>(8*width))) return 0;
    size_t pad=mulib_cdr_padding_(w->body.offset,width);
    if (!mulib_schemawire_can_write(&w->body,pad+width)) return 0;
    while(pad--) w->body.data[w->body.offset++]=0;
    return mulib_schemawire_uint_write(&w->body,width,w->big,v);
}
static inline int mulib_cdr_int_read(mulib_cdr_reader_t *r,unsigned width,int64_t *v)
{ uint64_t raw; if (!v||!mulib_cdr_uint_read(r,width,&raw)) return 0; *v=mulib_schemawire_signed(raw,width); return 1; }
static inline int mulib_cdr_int_write(mulib_cdr_writer_t *w,unsigned width,int64_t v)
{
    if (!mulib_cdr_width_(width)) return 0;
    uint64_t sign=UINT64_C(1)<<(width*8-1);
    if (v<-1-(int64_t)(sign-1)||v>(int64_t)(sign-1)) return 0;
    return mulib_cdr_uint_write(w,width,(uint64_t)v&(sign+(sign-1)));
}
static inline int mulib_cdr_bool_read(mulib_cdr_reader_t *r,int *v)
{
    if(!r||!v) return 0;
    mulib_cdr_reader_t c=*r; uint64_t raw;
    if (!mulib_cdr_uint_read(&c,1,&raw)||raw>1) return 0;
    *r=c; *v=(int)raw; return 1;
}
static inline int mulib_cdr_bool_write(mulib_cdr_writer_t *w,int v)
{ return (v==0||v==1)&&mulib_cdr_uint_write(w,1,(uint64_t)v); }
/** CDR string is uint32 count including terminal NUL. No interior NUL.
 * Octet sequence (string=0) is uint32 count excluding any terminator. */
static inline int mulib_cdr_bytes_read(mulib_cdr_reader_t *r,int string,mulib_schemawire_span_t *out)
{
    if(!r||!out) return 0;
    mulib_cdr_reader_t c=*r; uint64_t n; mulib_schemawire_span_t s;
    if (!mulib_cdr_uint_read(&c,4,&n)||n>SIZE_MAX||!mulib_schemawire_take(&c.body,(size_t)n,&s)) return 0;
    if (string) { if (!s.length||s.data[s.length-1]||memchr(s.data,0,s.length-1)) return 0; s.length--; }
    *r=c; *out=s; return 1;
}
static inline int mulib_cdr_bytes_write(mulib_cdr_writer_t *w,const void *p,size_t n,int string)
{
    size_t tail=string?1:0;
    if (!w||(!p&&n)||n>UINT32_MAX-tail||n>SIZE_MAX-tail-7||(string&&n&&memchr(p,0,n))) return 0;
    size_t h=4+mulib_cdr_padding_(w->body.offset,4);
    if (!mulib_schemawire_can_write(&w->body,h+n+tail)) return 0;
    if (n) memmove(w->body.data+w->body.offset+h,p,n);
    if (!mulib_cdr_uint_write(w,4,n+tail)) return 0;
    w->body.offset+=n;
    return !tail||mulib_schemawire_uint_write(&w->body,1,1,0);
}
#endif
