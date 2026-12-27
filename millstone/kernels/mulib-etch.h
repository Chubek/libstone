/** @file mulib-etch.h
 * @brief Apache Etch version-3 hashed binary message and scalar primitives.
 * Tiny integers, tagged scalars, bytes, UTF-8 strings, TCP packet framing.
 * Name hashes supplied by caller; custom/array traversal is schema-directed.
 */
#ifndef MULIB_ETCH_H
#define MULIB_ETCH_H
#include "mulib-schemawire.h"
enum mulib_etch_tag {
    MULIB_ETCH_NULL=0x80,MULIB_ETCH_NONE=0x81,MULIB_ETCH_FALSE=0x82,MULIB_ETCH_TRUE=0x83,
    MULIB_ETCH_BYTE=0x84,MULIB_ETCH_SHORT=0x85,MULIB_ETCH_INT=0x86,MULIB_ETCH_LONG=0x87,
    MULIB_ETCH_FLOAT=0x88,MULIB_ETCH_DOUBLE=0x89,MULIB_ETCH_BYTES=0x8b,
    MULIB_ETCH_ARRAY=0x91,MULIB_ETCH_EMPTY_STRING=0x92,MULIB_ETCH_STRING=0x93,MULIB_ETCH_CUSTOM=0x95
};
static inline unsigned mulib_etch_int_width(int64_t v)
{
    if(v>=-64&&v<=127) return 0;
    if(v>=INT8_MIN&&v<=INT8_MAX) return 1;
    if(v>=INT16_MIN&&v<=INT16_MAX) return 2;
    if(v>=INT32_MIN&&v<=INT32_MAX) return 4;
    return 8;
}
static inline int mulib_etch_int_read(mulib_schemawire_reader_t *r,int64_t *out)
{
    if(!r||!out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t t; int64_t v;
    if(!mulib_schemawire_uint_read(&c,1,1,&t)) return 0;
    if(t<128||t>=192) v=mulib_schemawire_signed(t,1);
    else if(t>=MULIB_ETCH_BYTE&&t<=MULIB_ETCH_LONG) {
        if(!mulib_schemawire_sint_read(&c,1u<<(unsigned)(t-MULIB_ETCH_BYTE),1,&v)) return 0;
    } else return 0;
    *r=c; *out=v; return 1;
}
static inline int mulib_etch_int_write(mulib_schemawire_writer_t *w,int64_t v)
{
    unsigned width=mulib_etch_int_width(v);
    if(!width) return mulib_schemawire_sint_write(w,1,1,v);
    unsigned tag=width==1?MULIB_ETCH_BYTE:width==2?MULIB_ETCH_SHORT:width==4?MULIB_ETCH_INT:MULIB_ETCH_LONG;
    return mulib_schemawire_can_write(w,1+width)&&mulib_schemawire_uint_write(w,1,1,tag)
        &&mulib_schemawire_sint_write(w,width,1,v);
}
static inline int mulib_etch_bytes_read(mulib_schemawire_reader_t *r,int string,mulib_schemawire_span_t *out)
{
    if(!r||!out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t t; int64_t n; mulib_schemawire_span_t b;
    if(!mulib_schemawire_uint_read(&c,1,1,&t)) return 0;
    if(string&&t==MULIB_ETCH_EMPTY_STRING) n=0;
    else if(t==(uint64_t)(string?MULIB_ETCH_STRING:MULIB_ETCH_BYTES)) {
        if(!mulib_etch_int_read(&c,&n)||n<0||n>INT32_MAX) return 0;
    } else return 0;
    if((uint64_t)n>SIZE_MAX||!mulib_schemawire_take(&c,(size_t)n,&b)||
       (string&&!mulib_schemawire_utf8(b.data,b.length))) return 0;
    *r=c; *out=b; return 1;
}
static inline int mulib_etch_bytes_write(mulib_schemawire_writer_t *w,int string,const void *p,size_t n)
{
    if((!p&&n)||n>INT32_MAX||(string&&!mulib_schemawire_utf8(p,n))) return 0;
    if(string&&!n) return mulib_schemawire_uint_write(w,1,1,MULIB_ETCH_EMPTY_STRING);
    size_t h=2+mulib_etch_int_width((int64_t)n);
    if(n>SIZE_MAX-h||!mulib_schemawire_can_write(w,h+n)) return 0;
    return mulib_schemawire_uint_write(w,1,1,string?MULIB_ETCH_STRING:MULIB_ETCH_BYTES)
        &&mulib_etch_int_write(w,(int64_t)n)&&mulib_schemawire_put(w,p,n);
}
typedef struct mulib_etch_scalar {
    unsigned tag; int64_t integer; uint64_t float_bits; mulib_schemawire_span_t bytes;
} mulib_etch_scalar_t;
static inline int mulib_etch_scalar_read(mulib_schemawire_reader_t *r,mulib_etch_scalar_t *out)
{
    if(!out||!mulib_schemawire_can_read(r,1)) return 0;
    mulib_schemawire_reader_t c=*r; unsigned tag=c.data[c.offset];
    mulib_etch_scalar_t v={tag,0,0,{NULL,0}};
    if(tag<128||tag>=192||(tag>=MULIB_ETCH_BYTE&&tag<=MULIB_ETCH_LONG)) {
        if(!mulib_etch_int_read(&c,&v.integer)) return 0;
    } else if(tag==MULIB_ETCH_FLOAT||tag==MULIB_ETCH_DOUBLE) {
        ++c.offset; if(!mulib_schemawire_uint_read(&c,tag==MULIB_ETCH_FLOAT?4:8,1,&v.float_bits)) return 0;
    } else if(tag==MULIB_ETCH_BYTES||tag==MULIB_ETCH_STRING||tag==MULIB_ETCH_EMPTY_STRING) {
        if(!mulib_etch_bytes_read(&c,tag!=MULIB_ETCH_BYTES,&v.bytes)) return 0;
    } else if(tag>=MULIB_ETCH_NULL&&tag<=MULIB_ETCH_TRUE) c.offset++;
    else return 0;
    *r=c; *out=v; return 1;
}
static inline int mulib_etch_scalar_write(mulib_schemawire_writer_t *w,const mulib_etch_scalar_t *v)
{
    if(!v) return 0;
    unsigned t=v->tag;
    if(t<128||(t>=192&&t<=255)||(t>=MULIB_ETCH_BYTE&&t<=MULIB_ETCH_LONG))
        return mulib_etch_int_write(w,v->integer);
    if(t>=MULIB_ETCH_NULL&&t<=MULIB_ETCH_TRUE) return mulib_schemawire_uint_write(w,1,1,t);
    if(t==MULIB_ETCH_FLOAT||t==MULIB_ETCH_DOUBLE) {
        unsigned n=t==MULIB_ETCH_FLOAT?4:8;
        return (n==8||v->float_bits<=UINT32_MAX)&&mulib_schemawire_can_write(w,n+1)
            &&mulib_schemawire_uint_write(w,1,1,t)&&mulib_schemawire_uint_write(w,n,1,v->float_bits);
    }
    if(t==MULIB_ETCH_BYTES||t==MULIB_ETCH_STRING||t==MULIB_ETCH_EMPTY_STRING)
        return mulib_etch_bytes_write(w,t!=MULIB_ETCH_BYTES,v->bytes.data,v->bytes.length);
    return 0;
}
/** Etch TCP packet: 0xdeadbeef, BE uint32 payload size, version-3 body.
 * Caller parses the message body. */
static inline int mulib_etch_frame_read(mulib_schemawire_reader_t *r,size_t max_payload,mulib_schemawire_span_t *out)
{
    if(!r||!out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t magic=0,n=0; mulib_schemawire_span_t s;
    if(!mulib_schemawire_uint_read(&c,4,1,&magic)||magic!=UINT64_C(0xdeadbeef)
       ||!mulib_schemawire_uint_read(&c,4,1,&n)||!n||n>max_payload||n>SIZE_MAX
       ||!mulib_schemawire_take(&c,(size_t)n,&s)||s.data[0]!=3) return 0;
    *r=c; *out=s; return 1;
}
static inline int mulib_etch_frame_write(mulib_schemawire_writer_t *w,const void *p,size_t n)
{
    if(!p||!n||n>UINT32_MAX||n>SIZE_MAX-8||((const unsigned char *)p)[0]!=3||
       !mulib_schemawire_can_write(w,n+8)) return 0;
    return mulib_schemawire_uint_write(w,4,1,0xdeadbeef)&&mulib_schemawire_uint_write(w,4,1,n)
        &&mulib_schemawire_put(w,p,n);
}
/** Top-level message (version byte) or nested CUSTOM (type byte), then
 * signed 32-bit type hash and nonnegative field count. Field keys use
 * mulib_etch_int_read; terminate with NONE (0x81) after exact count. */
static inline int mulib_etch_struct_read(mulib_schemawire_reader_t *r,int message,uint32_t max_fields,int32_t *hash,uint32_t *count)
{
    if(!r||!hash||!count) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t h; int64_t v,n;
    if(!mulib_schemawire_uint_read(&c,1,1,&h)||h!=(uint64_t)(message?3:MULIB_ETCH_CUSTOM)||
       !mulib_etch_int_read(&c,&v)||v<INT32_MIN||v>INT32_MAX||!mulib_etch_int_read(&c,&n)||
       n<0||n>INT32_MAX||(uint64_t)n>max_fields) return 0;
    *r=c; *hash=(int32_t)v; *count=(uint32_t)n; return 1;
}
static inline int mulib_etch_struct_write(mulib_schemawire_writer_t *w,int message,int32_t hash,uint32_t count)
{
    if(count>INT32_MAX||!mulib_schemawire_can_write(w,3+mulib_etch_int_width(hash)+mulib_etch_int_width(count))) return 0;
    return mulib_schemawire_uint_write(w,1,1,message?3:MULIB_ETCH_CUSTOM)
        &&mulib_etch_int_write(w,hash)&&mulib_etch_int_write(w,count);
}
#endif
