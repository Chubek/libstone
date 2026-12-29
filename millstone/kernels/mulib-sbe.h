/** @file mulib-sbe.h
 * @brief FIX Simple Binary Encoding wire helpers for the conventional
 * four-uint16 message header, two-uint16 group dimensions and uint32
 * variable data length. Schema decides endian, block sizes, offsets.
 */
#ifndef MULIB_SBE_H
#define MULIB_SBE_H
#include "mulib-schemawire.h"
typedef struct mulib_sbe_header {
    uint16_t block_length, template_id, schema_id, version;
} mulib_sbe_header_t;
typedef struct mulib_sbe_group { uint16_t block_length, count; } mulib_sbe_group_t;
static inline int mulib_sbe_header_read(mulib_schemawire_reader_t *r,int big,mulib_sbe_header_t *out)
{
    if (!r||!out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t b,t,s,v;
    if (!mulib_schemawire_uint_read(&c,2,big,&b)||!mulib_schemawire_uint_read(&c,2,big,&t)||
        !mulib_schemawire_uint_read(&c,2,big,&s)||!mulib_schemawire_uint_read(&c,2,big,&v)||
        !mulib_schemawire_can_read(&c,(size_t)b)) return 0;
    mulib_sbe_header_t h={(uint16_t)b,(uint16_t)t,(uint16_t)s,(uint16_t)v}; *out=h; *r=c; return 1;
}
static inline int mulib_sbe_header_write(mulib_schemawire_writer_t *w,int big,const mulib_sbe_header_t *h)
{
    if(!h||!mulib_schemawire_can_write(w,8)) return 0;
    return mulib_schemawire_uint_write(w,2,big,h->block_length)&&mulib_schemawire_uint_write(w,2,big,h->template_id)
        &&mulib_schemawire_uint_write(w,2,big,h->schema_id)&&mulib_schemawire_uint_write(w,2,big,h->version);
}
static inline int mulib_sbe_group_read(mulib_schemawire_reader_t *r,int big,uint16_t max_count,mulib_sbe_group_t *out)
{
    if (!r||!out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t b,n;
    if(!mulib_schemawire_uint_read(&c,2,big,&b)||!mulib_schemawire_uint_read(&c,2,big,&n)||n>max_count||
        (n&&b>(c.length-c.offset)/n)) return 0;
    mulib_sbe_group_t g={(uint16_t)b,(uint16_t)n}; *r=c; *out=g; return 1;
}
static inline int mulib_sbe_group_write(mulib_schemawire_writer_t *w,int big,const mulib_sbe_group_t *g)
{
    return g&&mulib_schemawire_can_write(w,4)&&mulib_schemawire_uint_write(w,2,big,g->block_length)
        &&mulib_schemawire_uint_write(w,2,big,g->count);
}
/** Read fixed scalar bits from the acting block; caller supplies field offset. */
static inline int mulib_sbe_fixed_read(mulib_schemawire_span_t block,size_t offset,unsigned width,int big,uint64_t *out)
{
    mulib_schemawire_reader_t r={block.data,block.length,offset};
    return mulib_schemawire_uint_read(&r,width,big,out);
}
static inline int mulib_sbe_vardata_read(mulib_schemawire_reader_t *r,unsigned len_width,int big,mulib_schemawire_span_t *out)
{
    if(!r||!out||(len_width!=1&&len_width!=2&&len_width!=4)) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t n; mulib_schemawire_span_t s;
    if(!mulib_schemawire_uint_read(&c,len_width,big,&n)||n>SIZE_MAX||!mulib_schemawire_take(&c,(size_t)n,&s)) return 0;
    *r=c; *out=s; return 1;
}
static inline int mulib_sbe_vardata_write(mulib_schemawire_writer_t *w,unsigned len_width,int big,const void *p,size_t n)
{
    if((!p&&n)||(len_width!=1&&len_width!=2&&len_width!=4)||((uint64_t)n>>(8*len_width))||
       n>SIZE_MAX-len_width||!mulib_schemawire_can_write(w,n+len_width)) return 0;
    if (n) memmove(w->data+w->offset+len_width,p,n);
    if (!mulib_schemawire_uint_write(w,len_width,big,n)) return 0;
    w->offset+=n; return 1;
}
#endif
