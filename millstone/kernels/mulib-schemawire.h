/** @file mulib-schemawire.h
 * @brief Allocation-free byte/bit primitives for schema-directed wire codecs.
 * All reads are transactional; single writes preflight complete ranges.
 * No implementation macro or external dependencies needed (C11/C++17).
 */
#ifndef MULIB_SCHEMAWIRE_H
#define MULIB_SCHEMAWIRE_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "mulib-datawire.h"

typedef struct mulib_schemawire_reader {
    const unsigned char *data;
    size_t length, offset;
} mulib_schemawire_reader_t;
typedef struct mulib_schemawire_writer {
    unsigned char *data;
    size_t capacity, offset;
} mulib_schemawire_writer_t;
typedef struct mulib_schemawire_span {
    const unsigned char *data;
    size_t length;
} mulib_schemawire_span_t;

static inline int mulib_schemawire_can_read(const mulib_schemawire_reader_t *r, size_t n)
{
    return r && (r->data || !r->length) && r->offset <= r->length && n <= r->length-r->offset;
}
static inline int mulib_schemawire_can_write(const mulib_schemawire_writer_t *w, size_t n)
{
    return w && (w->data || !w->capacity) && w->offset <= w->capacity && n <= w->capacity-w->offset;
}
static inline int mulib_schemawire_take(mulib_schemawire_reader_t *r, size_t n, mulib_schemawire_span_t *out)
{
    if (!r || !out) return 0;
    mulib_dw_reader core={r->data,r->length,r->offset}; mulib_dw_slice slice;
    if (mulib_dw_take(&core,n,&slice)!=MULIB_DW_OK) return 0;
    out->data=slice.data; out->length=slice.size; r->offset=core.pos; return 1;
}
static inline int mulib_schemawire_put(mulib_schemawire_writer_t *w, const void *p, size_t n)
{
    if (!w) return 0;
    mulib_dw_writer core={w->data,w->capacity,w->offset};
    if (mulib_dw_put(&core,p,n)!=MULIB_DW_OK) return 0;
    w->offset=core.pos; return 1;
}
/** Endian selector is 0 for little, nonzero for big. */
static inline int mulib_schemawire_uint_read(mulib_schemawire_reader_t *r,unsigned width,int big,uint64_t *v)
{
    if (!r) return 0;
    mulib_dw_reader core={r->data,r->length,r->offset};
    if (mulib_dw_uint(&core,width,big,v)!=MULIB_DW_OK) return 0;
    r->offset=core.pos; return 1;
}
static inline int mulib_schemawire_uint_write(mulib_schemawire_writer_t *w,unsigned width,int big,uint64_t v)
{
    if (!w) return 0;
    mulib_dw_writer core={w->data,w->capacity,w->offset};
    if (mulib_dw_write_uint(&core,width,big,v)!=MULIB_DW_OK) return 0;
    w->offset=core.pos; return 1;
}
static inline int64_t mulib_schemawire_signed(uint64_t value,unsigned width)
{
    if (!width || width>8) return 0;
    uint64_t sign=UINT64_C(1)<<(width*8-1), mask=sign+(sign-1);
    value &= mask;
    return value & sign ? -1-(int64_t)(mask-value) : (int64_t)value;
}
static inline int mulib_schemawire_sint_read(mulib_schemawire_reader_t *r,unsigned width,int big,int64_t *out)
{
    uint64_t v;
    if (!out || !mulib_schemawire_uint_read(r,width,big,&v)) return 0;
    *out=mulib_schemawire_signed(v,width); return 1;
}
static inline int mulib_schemawire_sint_write(mulib_schemawire_writer_t *w,unsigned width,int big,int64_t v)
{
    if (!width || width>8) return 0;
    uint64_t sign=UINT64_C(1)<<(width*8-1), mask=sign+(sign-1);
    if (v<(-1-(int64_t)(sign-1)) || v>(int64_t)(sign-1)) return 0;
    return mulib_schemawire_uint_write(w,width,big,(uint64_t)v&mask);
}
static inline uint64_t mulib_schemawire_zigzag(int64_t v)
{ return mulib_dw_zigzag(v); }
static inline int64_t mulib_schemawire_unzigzag(uint64_t v)
{ return mulib_dw_unzigzag(v); }
static inline size_t mulib_schemawire_varsize(uint64_t v)
{ return mulib_dw_uleb_size(v); }
static inline int mulib_schemawire_var_read(mulib_schemawire_reader_t *r,uint64_t *out,int canonical)
{
    if (!r) return 0;
    mulib_dw_reader core={r->data,r->length,r->offset};
    if (mulib_dw_uleb(&core,canonical,out)!=MULIB_DW_OK) return 0;
    r->offset=core.pos; return 1;
}
static inline int mulib_schemawire_var_write(mulib_schemawire_writer_t *w,uint64_t v)
{
    if (!w) return 0;
    mulib_dw_writer core={w->data,w->capacity,w->offset};
    if (mulib_dw_write_uleb(&core,v)!=MULIB_DW_OK) return 0;
    w->offset=core.pos; return 1;
}
static inline int mulib_schemawire_zig_read(mulib_schemawire_reader_t *r,int64_t *out)
{
    uint64_t v;
    if (!out || !mulib_schemawire_var_read(r,&v,1)) return 0;
    *out=mulib_schemawire_unzigzag(v); return 1;
}
static inline int mulib_schemawire_zig_write(mulib_schemawire_writer_t *w,int64_t v)
{
    return mulib_schemawire_var_write(w,mulib_schemawire_zigzag(v));
}
static inline int mulib_schemawire_utf8(const void *p,size_t n)
{
    const unsigned char *s=(const unsigned char *)p;
    if (!s && n) return 0;
    for (size_t i=0;i<n;) {
        unsigned c=s[i++], rest; uint32_t v,min;
        if (c<128) continue;
        if (c>=0xc2 && c<=0xdf) { v=c&31; rest=1; min=0x80; }
        else if (c>=0xe0 && c<=0xef) { v=c&15; rest=2; min=0x800; }
        else if (c>=0xf0 && c<=0xf4) { v=c&7; rest=3; min=0x10000; }
        else return 0;
        if (rest>n-i) return 0;
        while (rest--) { c=s[i++]; if ((c&192)!=128) return 0; v=(v<<6)|(c&63); }
        if (v<min || v>0x10ffff || (v>=0xd800 && v<=0xdfff)) return 0;
    }
    return 1;
}
#endif
