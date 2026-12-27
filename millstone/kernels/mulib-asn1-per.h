/** @file mulib-asn1-per.h
 * @brief ASN.1 unaligned PER bit primitives (X.691). No aligned PER,
 * fragmented lengths, open types, extension additions, or schema compiler.
 */
#ifndef MULIB_ASN1_PER_H
#define MULIB_ASN1_PER_H
#include "mulib-schemawire.h"

typedef struct mulib_asn1_per_reader {
    const unsigned char *data; size_t bit_length, bit_offset;
} mulib_asn1_per_reader_t;
typedef struct mulib_asn1_per_writer {
    unsigned char *data; size_t bit_capacity, bit_offset;
} mulib_asn1_per_writer_t;
static inline int mulib_asn1_per_bits_read(mulib_asn1_per_reader_t *r,unsigned n,uint64_t *out)
{
    if (!r || !out || (!r->data && r->bit_length) || n>64 ||
        r->bit_offset>r->bit_length || n>r->bit_length-r->bit_offset) return 0;
    uint64_t v=0;
    for (unsigned i=0;i<n;i++) {
        size_t b=r->bit_offset+i;
        v=(v<<1)|((r->data[b/8]>>(7-b%8))&1u);
    }
    r->bit_offset+=n; *out=v; return 1;
}
static inline int mulib_asn1_per_bits_write(mulib_asn1_per_writer_t *w,unsigned n,uint64_t v)
{
    if (!w || (!w->data && w->bit_capacity) || n>64 || (n<64 && v>>n) ||
        w->bit_offset>w->bit_capacity || n>w->bit_capacity-w->bit_offset) return 0;
    for (unsigned i=0;i<n;i++) {
        size_t b=w->bit_offset+i; unsigned char mask=(unsigned char)(1u<<(7-b%8));
        if ((v>>(n-1-i))&1) w->data[b/8]|=mask;
        else w->data[b/8]&=(unsigned char)~mask;
    }
    w->bit_offset+=n; return 1;
}
static inline unsigned mulib_asn1_per_bits_needed(uint64_t range)
{ unsigned n=0; while(range) { ++n; range>>=1; } return n; }
/** Finite unsigned or signed integer constraints represented as an unsigned
 * lower-bound-relative offset. span = maximum-minimum (inclusive). */
static inline int mulib_asn1_per_constrained_read(mulib_asn1_per_reader_t *r,uint64_t span,uint64_t *out)
{
    if (!r || !out) return 0;
    mulib_asn1_per_reader_t c=*r; uint64_t v;
    if (!mulib_asn1_per_bits_read(&c,mulib_asn1_per_bits_needed(span),&v) || v>span) return 0;
    *r=c; *out=v; return 1;
}
static inline int mulib_asn1_per_constrained_write(mulib_asn1_per_writer_t *w,uint64_t span,uint64_t offset)
{ return offset<=span && mulib_asn1_per_bits_write(w,mulib_asn1_per_bits_needed(span),offset); }
/** Nonfragmented unconstrained length determinant, 0..16383. */
static inline int mulib_asn1_per_length_read(mulib_asn1_per_reader_t *r,uint16_t *out)
{
    if (!r || !out) return 0;
    mulib_asn1_per_reader_t c=*r; uint64_t h,v;
    if (!mulib_asn1_per_bits_read(&c,8,&h)) return 0;
    v=h;
    if (h&128) {
        if (h&64 || !mulib_asn1_per_bits_read(&c,8,&v)) return 0;
        v|=(h&63)<<8; if (v<128) return 0;
    }
    *r=c; *out=(uint16_t)v; return 1;
}
static inline int mulib_asn1_per_length_write(mulib_asn1_per_writer_t *w,uint16_t n)
{
    if (n>=16384) return 0;
    return n<128 ? mulib_asn1_per_bits_write(w,8,n) : mulib_asn1_per_bits_write(w,16,UINT64_C(0x8000)|n);
}
#endif
