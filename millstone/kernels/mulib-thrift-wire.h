/** @file mulib-thrift-wire.h
 * @brief Apache Thrift Binary Protocol and Compact Protocol wire primitives.
 * Neither RPC transport nor generated IDL bindings. Caller owns schema/state.
 */
#ifndef MULIB_THRIFT_WIRE_H
#define MULIB_THRIFT_WIRE_H
#include "mulib-schemawire.h"

enum mulib_thrift_type {
    MULIB_THRIFT_STOP=0, MULIB_THRIFT_BOOL=2, MULIB_THRIFT_BYTE=3,
    MULIB_THRIFT_DOUBLE=4, MULIB_THRIFT_I16=6, MULIB_THRIFT_I32=8,
    MULIB_THRIFT_I64=10, MULIB_THRIFT_STRING=11, MULIB_THRIFT_STRUCT=12,
    MULIB_THRIFT_MAP=13, MULIB_THRIFT_SET=14, MULIB_THRIFT_LIST=15
};
typedef struct mulib_thrift_field { unsigned type; int16_t id; } mulib_thrift_field_t;
typedef struct mulib_thrift_collection { unsigned key_type, value_type; uint32_t count; } mulib_thrift_collection_t;

static inline int mulib_thrift_type_valid(unsigned t)
{
    switch(t) {
    case 2: case 3: case 4: case 6: case 8: case 10: case 11:
    case 12: case 13: case 14: case 15: return 1;
    default: return 0;
    }
}
static inline int mulib_thrift_binary_field_read(mulib_schemawire_reader_t *r,mulib_thrift_field_t *out)
{
    if (!r || !out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t t; int64_t i=0;
    if (!mulib_schemawire_uint_read(&c,1,1,&t) ||
        (t && (!mulib_thrift_type_valid((unsigned)t) || !mulib_schemawire_sint_read(&c,2,1,&i)))) return 0;
    out->type=(unsigned)t; out->id=(int16_t)i; *r=c; return 1;
}
static inline int mulib_thrift_binary_field_write(mulib_schemawire_writer_t *w,unsigned t,int16_t id)
{
    if ((t && !mulib_thrift_type_valid(t)) || !mulib_schemawire_can_write(w,t?3:1)) return 0;
    return mulib_schemawire_uint_write(w,1,1,t) && (!t || mulib_schemawire_sint_write(w,2,1,id));
}
static inline int mulib_thrift_binary_collection_read(mulib_schemawire_reader_t *r,int map,uint32_t max_count,mulib_thrift_collection_t *out)
{
    if (!r || !out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t k=0,v,n;
    if ((map && (!mulib_schemawire_uint_read(&c,1,1,&k) || !mulib_thrift_type_valid((unsigned)k))) ||
        !mulib_schemawire_uint_read(&c,1,1,&v) || !mulib_thrift_type_valid((unsigned)v) ||
        !mulib_schemawire_uint_read(&c,4,1,&n) || n>INT32_MAX || n>max_count) return 0;
    out->key_type=(unsigned)k; out->value_type=(unsigned)v; out->count=(uint32_t)n; *r=c; return 1;
}
static inline int mulib_thrift_binary_collection_write(mulib_schemawire_writer_t *w,int map,unsigned k,unsigned v,uint32_t n)
{
    if (n>INT32_MAX || !mulib_thrift_type_valid(v) || (map && !mulib_thrift_type_valid(k)) ||
        !mulib_schemawire_can_write(w,map?6:5)) return 0;
    return (!map || mulib_schemawire_uint_write(w,1,1,k)) && mulib_schemawire_uint_write(w,1,1,v)
        && mulib_schemawire_uint_write(w,4,1,n);
}
static inline int mulib_thrift_binary_bytes_read(mulib_schemawire_reader_t *r,mulib_schemawire_span_t *out)
{
    if (!r || !out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t n; mulib_schemawire_span_t s;
    if (!mulib_schemawire_uint_read(&c,4,1,&n) || n>INT32_MAX || n>SIZE_MAX ||
        !mulib_schemawire_take(&c,(size_t)n,&s)) return 0;
    *r=c; *out=s; return 1;
}
static inline int mulib_thrift_binary_bytes_write(mulib_schemawire_writer_t *w,const void *p,size_t n)
{
    if ((!p && n) || n>INT32_MAX || n>SIZE_MAX-4 || !mulib_schemawire_can_write(w,4+n)) return 0;
    return mulib_schemawire_uint_write(w,4,1,n) && mulib_schemawire_put(w,p,n);
}
/** Binary message header, strict version 1 only. */
typedef struct mulib_thrift_message {
    unsigned type; int32_t sequence_id; mulib_schemawire_span_t name;
} mulib_thrift_message_t;
static inline int mulib_thrift_binary_message_read(mulib_schemawire_reader_t *r,mulib_thrift_message_t *out)
{
    if (!r || !out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t v; int64_t seq; mulib_schemawire_span_t s;
    if (!mulib_schemawire_uint_read(&c,4,1,&v) || (v&UINT64_C(0xffffff00))!=UINT64_C(0x80010000) ||
        (v&255)<1 || (v&255)>4 || !mulib_thrift_binary_bytes_read(&c,&s) ||
        !mulib_schemawire_utf8(s.data,s.length) || !mulib_schemawire_sint_read(&c,4,1,&seq)) return 0;
    out->type=(unsigned)(v&255); out->sequence_id=(int32_t)seq; out->name=s; *r=c; return 1;
}
static inline int mulib_thrift_binary_message_write(mulib_schemawire_writer_t *w,unsigned t,int32_t seq,const void *name,size_t n)
{
    if (t<1 || t>4 || n>INT32_MAX || n>SIZE_MAX-12 || !mulib_schemawire_utf8(name,n) ||
        !mulib_schemawire_can_write(w,n+12)) return 0;
    return mulib_schemawire_uint_write(w,4,1,UINT64_C(0x80010000)|t)
        && mulib_thrift_binary_bytes_write(w,name,n) && mulib_schemawire_sint_write(w,4,1,seq);
}
/** Unknown-field skipping with hard depth (<=64) and caller value budget.
 * Reader and budget are unchanged on failure. */
static inline int mulib_thrift_binary_skip_impl(mulib_schemawire_reader_t *r,unsigned t,unsigned depth,size_t *budget)
{
    uint64_t raw; mulib_schemawire_span_t s; mulib_thrift_field_t f; mulib_thrift_collection_t a;
    if (!*budget || !depth) return 0;
    --*budget;
    switch(t) {
    case MULIB_THRIFT_BOOL: return mulib_schemawire_uint_read(r,1,1,&raw) && raw<=1;
    case MULIB_THRIFT_BYTE: return mulib_schemawire_uint_read(r,1,1,&raw);
    case MULIB_THRIFT_I16: return mulib_schemawire_uint_read(r,2,1,&raw);
    case MULIB_THRIFT_I32: return mulib_schemawire_uint_read(r,4,1,&raw);
    case MULIB_THRIFT_I64: case MULIB_THRIFT_DOUBLE: return mulib_schemawire_uint_read(r,8,1,&raw);
    case MULIB_THRIFT_STRING: return mulib_thrift_binary_bytes_read(r,&s);
    case MULIB_THRIFT_STRUCT:
        do {
            if (!mulib_thrift_binary_field_read(r,&f)) return 0;
            if (f.type && !mulib_thrift_binary_skip_impl(r,f.type,depth-1,budget)) return 0;
        } while(f.type);
        return 1;
    case MULIB_THRIFT_LIST: case MULIB_THRIFT_SET: case MULIB_THRIFT_MAP:
        if (!mulib_thrift_binary_collection_read(r,t==MULIB_THRIFT_MAP,UINT32_MAX,&a) || a.count>*budget) return 0;
        for (uint32_t i=0;i<a.count;i++) {
            if (a.key_type && !mulib_thrift_binary_skip_impl(r,a.key_type,depth-1,budget)) return 0;
            if (!mulib_thrift_binary_skip_impl(r,a.value_type,depth-1,budget)) return 0;
        }
        return 1;
    default: return 0;
    }
}
static inline int mulib_thrift_binary_skip(mulib_schemawire_reader_t *r,unsigned t,unsigned depth,size_t *budget)
{
    if (!r || !budget || depth>64) return 0;
    mulib_schemawire_reader_t c=*r; size_t b=*budget;
    if (!mulib_thrift_binary_skip_impl(&c,t,depth,&b)) return 0;
    *r=c; *budget=b; return 1;
}

/** Compact wire type nibbles (bool true/false encoded in field header). */
enum mulib_thrift_compact_type {
    MULIB_THRIFT_C_STOP=0, MULIB_THRIFT_C_TRUE=1, MULIB_THRIFT_C_FALSE=2,
    MULIB_THRIFT_C_BYTE=3, MULIB_THRIFT_C_I16=4, MULIB_THRIFT_C_I32=5,
    MULIB_THRIFT_C_I64=6, MULIB_THRIFT_C_DOUBLE=7, MULIB_THRIFT_C_BINARY=8,
    MULIB_THRIFT_C_LIST=9, MULIB_THRIFT_C_SET=10, MULIB_THRIFT_C_MAP=11,
    MULIB_THRIFT_C_STRUCT=12
};
static inline int mulib_thrift_compact_field_read(mulib_schemawire_reader_t *r,int16_t previous,mulib_thrift_field_t *out)
{
    if (!r || !out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t h; int64_t id=0; unsigned t,delta;
    if (!mulib_schemawire_uint_read(&c,1,0,&h)) return 0;
    t=(unsigned)(h&15); delta=(unsigned)(h>>4);
    if ((!t && delta) || t>12) return 0;
    if (t) {
        if (delta) id=(int64_t)previous+delta;
        else if (!mulib_schemawire_zig_read(&c,&id)) return 0;
        if (id<INT16_MIN || id>INT16_MAX) return 0;
    }
    out->type=t; out->id=(int16_t)id; *r=c; return 1;
}
static inline int mulib_thrift_compact_field_write(mulib_schemawire_writer_t *w,unsigned t,int16_t previous,int16_t id)
{
    if (t>12) return 0;
    if (!t) return mulib_schemawire_uint_write(w,1,0,0);
    int32_t delta=(int32_t)id-(int32_t)previous;
    if (delta>0 && delta<16) return mulib_schemawire_uint_write(w,1,0,((unsigned)delta<<4)|t);
    if (!mulib_schemawire_can_write(w,1+mulib_schemawire_varsize(mulib_schemawire_zigzag(id)))) return 0;
    return mulib_schemawire_uint_write(w,1,0,t) && mulib_schemawire_zig_write(w,id);
}
static inline int mulib_thrift_compact_collection_read(mulib_schemawire_reader_t *r,int map,uint32_t max_count,mulib_thrift_collection_t *out)
{
    if (!r || !out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t h,n,k=0,v=0;
    if (map) {
        if (!mulib_schemawire_var_read(&c,&n,1) || n>INT32_MAX) return 0;
        if (n) {
            if (!mulib_schemawire_uint_read(&c,1,0,&h)) return 0;
            k=h>>4; v=h&15;
            if (!k || k>12 || !v || v>12) return 0;
        }
    } else {
        if (!mulib_schemawire_uint_read(&c,1,0,&h)) return 0;
        v=h&15; n=h>>4;
        if (!v || v>12 || (n==15 && !mulib_schemawire_var_read(&c,&n,1))) return 0;
    }
    if (n>INT32_MAX || n>max_count) return 0;
    out->key_type=(unsigned)k; out->value_type=(unsigned)v; out->count=(uint32_t)n; *r=c; return 1;
}
static inline int mulib_thrift_compact_collection_write(mulib_schemawire_writer_t *w,int map,unsigned k,unsigned v,uint32_t n)
{
    if (n>INT32_MAX || ((!map || n) && (!v || v>12)) || (map && n && (!k || k>12))) return 0;
    if (map) {
        if (!mulib_schemawire_can_write(w,mulib_schemawire_varsize(n)+(n?1:0))) return 0;
        return mulib_schemawire_var_write(w,n) && (!n || mulib_schemawire_uint_write(w,1,0,(k<<4)|v));
    }
    if (n<15) return mulib_schemawire_uint_write(w,1,0,(n<<4)|v);
    if (!mulib_schemawire_can_write(w,1+mulib_schemawire_varsize(n))) return 0;
    return mulib_schemawire_uint_write(w,1,0,240|v) && mulib_schemawire_var_write(w,n);
}
static inline int mulib_thrift_compact_bytes_read(mulib_schemawire_reader_t *r,mulib_schemawire_span_t *out)
{
    if (!r || !out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t n; mulib_schemawire_span_t s;
    if (!mulib_schemawire_var_read(&c,&n,1) || n>INT32_MAX || n>SIZE_MAX ||
        !mulib_schemawire_take(&c,(size_t)n,&s)) return 0;
    *r=c; *out=s; return 1;
}
static inline int mulib_thrift_compact_bytes_write(mulib_schemawire_writer_t *w,const void *p,size_t n)
{
    if ((!p && n) || n>INT32_MAX) return 0;
    size_t h=mulib_schemawire_varsize(n);
    if (n>SIZE_MAX-h || !mulib_schemawire_can_write(w,h+n)) return 0;
    return mulib_schemawire_var_write(w,n) && mulib_schemawire_put(w,p,n);
}
static inline int mulib_thrift_compact_skip_(mulib_schemawire_reader_t *r,unsigned t,int field,
    unsigned depth,size_t *budget)
{
    uint64_t raw;
    mulib_schemawire_span_t span;
    mulib_thrift_collection_t collection;
    if (!depth || !*budget) return 0;
    --*budget;
    switch(t) {
    case MULIB_THRIFT_C_TRUE: case MULIB_THRIFT_C_FALSE:
        return field || (mulib_schemawire_uint_read(r,1,0,&raw) &&
            (raw==MULIB_THRIFT_C_TRUE || raw==MULIB_THRIFT_C_FALSE));
    case MULIB_THRIFT_C_BYTE: return mulib_schemawire_uint_read(r,1,0,&raw);
    case MULIB_THRIFT_C_I16: return mulib_schemawire_var_read(r,&raw,1) && raw<=UINT16_MAX;
    case MULIB_THRIFT_C_I32: return mulib_schemawire_var_read(r,&raw,1) && raw<=UINT32_MAX;
    case MULIB_THRIFT_C_I64: return mulib_schemawire_var_read(r,&raw,1);
    case MULIB_THRIFT_C_DOUBLE: return mulib_schemawire_uint_read(r,8,0,&raw);
    case MULIB_THRIFT_C_BINARY: return mulib_thrift_compact_bytes_read(r,&span);
    case MULIB_THRIFT_C_STRUCT: {
        int16_t previous=0;
        for (;;) {
            mulib_thrift_field_t member;
            if (!mulib_thrift_compact_field_read(r,previous,&member)) return 0;
            if (!member.type) return 1;
            if (!mulib_thrift_compact_skip_(r,member.type,1,depth-1,budget)) return 0;
            previous=member.id;
        }
    }
    case MULIB_THRIFT_C_LIST: case MULIB_THRIFT_C_SET: case MULIB_THRIFT_C_MAP:
        if (!mulib_thrift_compact_collection_read(r,t==MULIB_THRIFT_C_MAP,UINT32_MAX,&collection) ||
            collection.count>*budget/(t==MULIB_THRIFT_C_MAP?2:1)) return 0;
        for (uint32_t i=0;i<collection.count;i++) {
            if (collection.key_type &&
                !mulib_thrift_compact_skip_(r,collection.key_type,0,depth-1,budget)) return 0;
            if (!mulib_thrift_compact_skip_(r,collection.value_type,0,depth-1,budget)) return 0;
        }
        return 1;
    default: return 0;
    }
}
/** Skip a Compact value using Compact type nibbles. Set field nonzero when
 * the field header has already been consumed (booleans are in that header).
 * A collection boolean instead consumes one byte. Like Binary skip, each
 * value costs one budget unit and reader/budget are unchanged on failure. */
static inline int mulib_thrift_compact_skip(mulib_schemawire_reader_t *r,unsigned t,int field,
    unsigned depth,size_t *budget)
{
    if (!mulib_schemawire_can_read(r,0) || !budget || depth>64) return 0;
    mulib_schemawire_reader_t c=*r;
    size_t b=*budget;
    if (!mulib_thrift_compact_skip_(&c,t,field,depth,&b)) return 0;
    *r=c; *budget=b; return 1;
}
static inline int mulib_thrift_compact_message_read(mulib_schemawire_reader_t *r,mulib_thrift_message_t *out)
{
    if (!r || !out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t h,v,seq; mulib_schemawire_span_t s;
    if (!mulib_schemawire_uint_read(&c,1,0,&h) || h!=0x82 || !mulib_schemawire_uint_read(&c,1,0,&v) ||
        (v&31)!=1 || (v>>5)<1 || (v>>5)>4 || !mulib_schemawire_var_read(&c,&seq,1) || seq>UINT32_MAX ||
        !mulib_thrift_compact_bytes_read(&c,&s) || !mulib_schemawire_utf8(s.data,s.length)) return 0;
    out->type=(unsigned)(v>>5); out->sequence_id=(int32_t)mulib_schemawire_signed(seq,4); out->name=s; *r=c; return 1;
}
static inline int mulib_thrift_compact_message_write(mulib_schemawire_writer_t *w,unsigned t,int32_t seq,const void *name,size_t n)
{
    if (t<1 || t>4 || n>INT32_MAX || !mulib_schemawire_utf8(name,n)) return 0;
    size_t h=2+mulib_schemawire_varsize((uint32_t)seq)+mulib_schemawire_varsize(n);
    if (n>SIZE_MAX-h || !mulib_schemawire_can_write(w,n+h)) return 0;
    return mulib_schemawire_uint_write(w,1,0,0x82) && mulib_schemawire_uint_write(w,1,0,(t<<5)|1)
        && mulib_schemawire_var_write(w,(uint32_t)seq) && mulib_thrift_compact_bytes_write(w,name,n);
}
#endif
