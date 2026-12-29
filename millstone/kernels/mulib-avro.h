/** @file mulib-avro.h
 * @brief Apache Avro schema-selected binary value primitives (no OCF or
 * schema resolution). All operations transactional and allocation-free.
 */
#ifndef MULIB_AVRO_H
#define MULIB_AVRO_H
#include "mulib-schemawire.h"

static inline int mulib_avro_read_long(mulib_schemawire_reader_t *r,int64_t *v)
{ return mulib_schemawire_zig_read(r,v); }
static inline int mulib_avro_write_long(mulib_schemawire_writer_t *w,int64_t v)
{ return mulib_schemawire_zig_write(w,v); }
static inline int mulib_avro_read_int(mulib_schemawire_reader_t *r,int32_t *v)
{
    if (!r || !v) return 0;
    mulib_schemawire_reader_t c=*r; int64_t x;
    if (!mulib_avro_read_long(&c,&x) || x<INT32_MIN || x>INT32_MAX) return 0;
    *r=c; *v=(int32_t)x; return 1;
}
static inline int mulib_avro_write_int(mulib_schemawire_writer_t *w,int32_t v)
{ return mulib_avro_write_long(w,v); }
static inline int mulib_avro_read_bool(mulib_schemawire_reader_t *r,int *v)
{
    if (!v || !mulib_schemawire_can_read(r,1) || r->data[r->offset]>1) return 0;
    *v=r->data[r->offset++]; return 1;
}
static inline int mulib_avro_write_bool(mulib_schemawire_writer_t *w,int v)
{ return (v==0 || v==1) && mulib_schemawire_uint_write(w,1,0,(uint64_t)v); }
/** Raw IEEE754 bits, independent of host floating representation. */
static inline int mulib_avro_read_float_bits(mulib_schemawire_reader_t *r,unsigned width,uint64_t *v)
{ return (width==4 || width==8) && mulib_schemawire_uint_read(r,width,0,v); }
static inline int mulib_avro_write_float_bits(mulib_schemawire_writer_t *w,unsigned width,uint64_t v)
{ return (width==4 || width==8) && mulib_schemawire_uint_write(w,width,0,v); }
/** UTF-8 checked when string!=0; bytes can contain anything. */
static inline int mulib_avro_read_bytes(mulib_schemawire_reader_t *r,int string,mulib_schemawire_span_t *v)
{
    if (!r || !v) return 0;
    mulib_schemawire_reader_t c=*r; int64_t n; mulib_schemawire_span_t s;
    if (!mulib_avro_read_long(&c,&n) || n<0 || (uint64_t)n>SIZE_MAX ||
        !mulib_schemawire_take(&c,(size_t)n,&s) ||
        (string && !mulib_schemawire_utf8(s.data,s.length))) return 0;
    *r=c; *v=s; return 1;
}
static inline int mulib_avro_write_bytes(mulib_schemawire_writer_t *w,const void *p,size_t n,int string)
{
    if ((!p && n) || n>INT64_MAX || (string && !mulib_schemawire_utf8(p,n))) return 0;
    size_t h=mulib_schemawire_varsize((uint64_t)n<<1);
    if (n>SIZE_MAX-h || !mulib_schemawire_can_write(w,h+n)) return 0;
    /* Move first: the prefix may overlap the original input. */
    if (n) memmove(w->data+w->offset+h,p,n);
    if (!mulib_avro_write_long(w,(int64_t)n)) return 0;
    w->offset+=n; return 1;
}
/** Union branch index or enum ordinal (0 <= i < count). */
static inline int mulib_avro_read_index(mulib_schemawire_reader_t *r,uint64_t count,uint64_t *out)
{
    if (!r || !out) return 0;
    mulib_schemawire_reader_t c=*r; int64_t n;
    if (!mulib_avro_read_long(&c,&n) || n<0 || (uint64_t)n>=count) return 0;
    *r=c; *out=(uint64_t)n; return 1;
}
static inline int mulib_avro_write_index(mulib_schemawire_writer_t *w,uint64_t count,uint64_t v)
{ return v<count && v<=INT64_MAX && mulib_avro_write_long(w,(int64_t)v); }

typedef struct mulib_avro_block {
    uint64_t count;
    int has_size;
    size_t size;
} mulib_avro_block_t;
/** Array/map block header. Count zero terminates. Negative count includes
 * byte-size; caller must consume exactly size bytes for that block. */
static inline int mulib_avro_read_block(mulib_schemawire_reader_t *r,uint64_t max_count,mulib_avro_block_t *out)
{
    if (!r || !out) return 0;
    mulib_schemawire_reader_t c=*r; int64_t n,z;
    mulib_avro_block_t b={0,0,0};
    if (!mulib_avro_read_long(&c,&n) || n==INT64_MIN) return 0;
    b.count=n<0?(uint64_t)-n:(uint64_t)n;
    if (b.count>max_count) return 0;
    if (n<0) {
        if (!mulib_avro_read_long(&c,&z) || z<0 || (uint64_t)z>SIZE_MAX ||
            !mulib_schemawire_can_read(&c,(size_t)z)) return 0;
        b.size=(size_t)z; b.has_size=1;
    }
    *r=c; *out=b; return 1;
}
static inline int mulib_avro_write_block(mulib_schemawire_writer_t *w,uint64_t count,int has_size,size_t size)
{
    if (count>INT64_MAX || (has_size && (!count || size>INT64_MAX))) return 0;
    int64_t n=has_size?-(int64_t)count:(int64_t)count;
    size_t h=mulib_schemawire_varsize(mulib_schemawire_zigzag(n));
    if (has_size) h+=mulib_schemawire_varsize((uint64_t)size<<1);
    if (!mulib_schemawire_can_write(w,h)) return 0;
    return mulib_avro_write_long(w,n) && (!has_size || mulib_avro_write_long(w,(int64_t)size));
}
#endif
