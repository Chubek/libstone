/** @file mulib-bond.h
 * @brief Microsoft Bond Compact Binary v1/v2 field and container wire
 * primitives. Wire type IDs follow the published meta-schema.
 * Fast/Simple Binary, schema defaults and generated bindings not included.
 */
#ifndef MULIB_BOND_H
#define MULIB_BOND_H
#include "mulib-schemawire.h"
enum mulib_bond_type {
    MULIB_BOND_STOP=0, MULIB_BOND_STOP_BASE=1, MULIB_BOND_BOOL=2,
    MULIB_BOND_UINT8=3, MULIB_BOND_UINT16=4, MULIB_BOND_UINT32=5, MULIB_BOND_UINT64=6,
    MULIB_BOND_FLOAT=7, MULIB_BOND_DOUBLE=8, MULIB_BOND_STRING=9,
    MULIB_BOND_STRUCT=10, MULIB_BOND_LIST=11, MULIB_BOND_SET=12, MULIB_BOND_MAP=13,
    MULIB_BOND_INT8=14, MULIB_BOND_INT16=15, MULIB_BOND_INT32=16, MULIB_BOND_INT64=17,
    MULIB_BOND_WSTRING=18
};
typedef struct mulib_bond_field { unsigned type; uint16_t id; } mulib_bond_field_t;
typedef struct mulib_bond_collection { unsigned key_type,value_type; uint32_t count; } mulib_bond_collection_t;
static inline int mulib_bond_header_read(mulib_schemawire_reader_t *r,unsigned *version)
{
    if(!r||!version) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t magic,v;
    if(!mulib_schemawire_uint_read(&c,2,0,&magic)||magic!=0x4243||
       !mulib_schemawire_uint_read(&c,2,0,&v)||(v!=1&&v!=2)) return 0;
    *r=c; *version=(unsigned)v; return 1;
}
static inline int mulib_bond_header_write(mulib_schemawire_writer_t *w,unsigned version)
{
    return (version==1||version==2)&&mulib_schemawire_can_write(w,4)
        &&mulib_schemawire_uint_write(w,2,0,0x4243)&&mulib_schemawire_uint_write(w,2,0,version);
}
static inline int mulib_bond_field_read(mulib_schemawire_reader_t *r,mulib_bond_field_t *out)
{
    if(!r||!out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t h,id; unsigned t;
    if(!mulib_schemawire_uint_read(&c,1,0,&h)) return 0;
    t=(unsigned)(h&31); id=h>>5;
    if(t>18||((t==0||t==1)&&id)) return 0;
    if(id==6) { if(!mulib_schemawire_uint_read(&c,1,0,&id)||id<=5) return 0; }
    else if(id==7) { if(!mulib_schemawire_uint_read(&c,2,0,&id)||id<=255) return 0; }
    out->type=t; out->id=(uint16_t)id; *r=c; return 1;
}
static inline int mulib_bond_field_write(mulib_schemawire_writer_t *w,unsigned t,uint16_t id)
{
    if(t>18||((t==0||t==1)&&id)) return 0;
    if(id<=5) return mulib_schemawire_uint_write(w,1,0,t|((unsigned)id<<5));
    unsigned width=id<=255?1:2;
    return mulib_schemawire_can_write(w,1+width)&&mulib_schemawire_uint_write(w,1,0,t|((width==1?6u:7u)<<5))
        &&mulib_schemawire_uint_write(w,width,0,id);
}
static inline int mulib_bond_collection_read(mulib_schemawire_reader_t *r,unsigned version,int map,uint32_t max_count,mulib_bond_collection_t *out)
{
    if(!r||!out||(version!=1&&version!=2)) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t k=0,v,h,n=0;
    if(map && (!mulib_schemawire_uint_read(&c,1,0,&k)||k<2||k>18)) return 0;
    if(!mulib_schemawire_uint_read(&c,1,0,&h)) return 0;
    v=h&31;
    if(v<2||v>18||((map||version==1)&&(h>>5))) return 0;
    if(!map&&version==2&&(h>>5)) n=(h>>5)-1;
    else if(!mulib_schemawire_var_read(&c,&n,1)) return 0;
    if(n>max_count) return 0;
    out->key_type=(unsigned)k; out->value_type=(unsigned)v; out->count=(uint32_t)n; *r=c; return 1;
}
static inline int mulib_bond_collection_write(mulib_schemawire_writer_t *w,unsigned version,int map,unsigned k,unsigned v,uint32_t n)
{
    if((version!=1&&version!=2)||v<2||v>18||(map&&(k<2||k>18))) return 0;
    if(!map&&version==2&&n<7) return mulib_schemawire_uint_write(w,1,0,v|((n+1)<<5));
    if(!mulib_schemawire_can_write(w,(map?2:1)+mulib_schemawire_varsize(n))) return 0;
    return (!map||mulib_schemawire_uint_write(w,1,0,k))&&mulib_schemawire_uint_write(w,1,0,v)&&mulib_schemawire_var_write(w,n);
}
/** Numeric width chosen by Bond type. Unsigned 8-bit is fixed; others
 * ULEB128. Signed 8-bit is fixed; others ZigZag. */
static inline int mulib_bond_uint_read(mulib_schemawire_reader_t *r,unsigned width,uint64_t *out)
{
    if(!r||!out||(width!=1&&width!=2&&width!=4&&width!=8)) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t v;
    if(width==1) { if(!mulib_schemawire_uint_read(&c,1,0,&v)) return 0; }
    else if(!mulib_schemawire_var_read(&c,&v,1)) return 0;
    if(width<8&&v>>(8*width)) return 0;
    *r=c; *out=v; return 1;
}
static inline int mulib_bond_uint_write(mulib_schemawire_writer_t *w,unsigned width,uint64_t v)
{
    if((width!=1&&width!=2&&width!=4&&width!=8)||(width<8&&v>>(8*width))) return 0;
    return width==1?mulib_schemawire_uint_write(w,1,0,v):mulib_schemawire_var_write(w,v);
}
static inline int mulib_bond_int_read(mulib_schemawire_reader_t *r,unsigned width,int64_t *out)
{
    uint64_t raw;
    if(!out||!mulib_bond_uint_read(r,width,&raw)) return 0;
    *out=width==1?mulib_schemawire_signed(raw,1):mulib_schemawire_unzigzag(raw); return 1;
}
static inline int mulib_bond_int_write(mulib_schemawire_writer_t *w,unsigned width,int64_t v)
{
    if(width==1) return mulib_schemawire_sint_write(w,1,0,v);
    return mulib_bond_uint_write(w,width,mulib_schemawire_zigzag(v));
}
/** String length counts UTF8 bytes or UTF16LE code units. UTF16 code-unit
 * payload returned raw; caller validates surrogate pairing if needed. */
static inline int mulib_bond_string_read(mulib_schemawire_reader_t *r,int wide,mulib_schemawire_span_t *out)
{
    if(!r||!out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t n; mulib_schemawire_span_t s;
    if(!mulib_schemawire_var_read(&c,&n,1)||n>UINT32_MAX||n>SIZE_MAX/(wide?2:1)||
       !mulib_schemawire_take(&c,(size_t)n*(wide?2:1),&s)||(!wide&&!mulib_schemawire_utf8(s.data,s.length))) return 0;
    *r=c; *out=s; return 1;
}
static inline int mulib_bond_string_write(mulib_schemawire_writer_t *w,int wide,const void *p,size_t n)
{
    if((!p&&n)||(wide&&(n&1))||(!wide&&!mulib_schemawire_utf8(p,n))) return 0;
    size_t units=wide?n/2:n,h=mulib_schemawire_varsize(units);
    if(units>UINT32_MAX||n>SIZE_MAX-h||!mulib_schemawire_can_write(w,n+h)) return 0;
    if(n) memmove(w->data+w->offset+h,p,n);
    if(!mulib_schemawire_var_write(w,units)) return 0;
    w->offset+=n; return 1;
}
/** v2 non-base struct: a byte-size prefix covering fields + final STOP. */
static inline int mulib_bond_v2_struct_read(mulib_schemawire_reader_t *r,mulib_schemawire_span_t *out)
{
    if(!r||!out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t n; mulib_schemawire_span_t s;
    if(!mulib_schemawire_var_read(&c,&n,1)||!n||n>UINT32_MAX||n>SIZE_MAX||
       !mulib_schemawire_take(&c,(size_t)n,&s)||s.data[s.length-1]!=0) return 0;
    *r=c; *out=s; return 1;
}
static inline int mulib_bond_v2_struct_write(mulib_schemawire_writer_t *w,const void *p,size_t n)
{
    if(!p||!n||n>UINT32_MAX||((const unsigned char *)p)[n-1]) return 0;
    size_t h=mulib_schemawire_varsize(n);
    if(n>SIZE_MAX-h||!mulib_schemawire_can_write(w,n+h)) return 0;
    memmove(w->data+w->offset+h,p,n);
    if(!mulib_schemawire_var_write(w,n)) return 0;
    w->offset+=n; return 1;
}
#endif
