/** @file mulib-asn1-oer.h
 * @brief ASN.1 Octet Encoding Rules primitive length and integer operations.
 * Minimal lengths (COER-compatible subset), no structural schema encoding.
 */
#ifndef MULIB_ASN1_OER_H
#define MULIB_ASN1_OER_H
#include "mulib-ber.h"
static inline int mulib_asn1_oer_length_read(mulib_schemawire_reader_t *r,size_t *out)
{
    if (!r || !out) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t h,n;
    if (!mulib_schemawire_uint_read(&c,1,1,&h)) return 0;
    n=h;
    if (h&128) {
        unsigned z=(unsigned)(h&127);
        if (!z || z>sizeof(size_t) || !mulib_schemawire_can_read(&c,z) || !c.data[c.offset] ||
            !mulib_schemawire_uint_read(&c,z,1,&n) || n<128) return 0;
    }
    if (n>SIZE_MAX) return 0;
    *r=c; *out=(size_t)n; return 1;
}
static inline size_t mulib_asn1_oer_length_size(size_t n)
{
    if (n<128) return 1;
    size_t h=1; while(n) { h++; n>>=8; } return h;
}
static inline int mulib_asn1_oer_length_write(mulib_schemawire_writer_t *w,size_t n)
{
    size_t h=mulib_asn1_oer_length_size(n);
    if (!mulib_schemawire_can_write(w,h)) return 0;
    if (h==1) return mulib_schemawire_uint_write(w,1,1,n);
    return mulib_schemawire_uint_write(w,1,1,128|(h-1))
        && mulib_schemawire_uint_write(w,(unsigned)(h-1),1,n);
}
static inline int mulib_asn1_oer_bytes_read(mulib_schemawire_reader_t *r,mulib_schemawire_span_t *out)
{
    if (!r || !out) return 0;
    mulib_schemawire_reader_t c=*r; size_t n; mulib_schemawire_span_t s;
    if (!mulib_asn1_oer_length_read(&c,&n) || !mulib_schemawire_take(&c,n,&s)) return 0;
    *r=c; *out=s; return 1;
}
static inline int mulib_asn1_oer_bytes_write(mulib_schemawire_writer_t *w,const void *p,size_t n)
{
    size_t h=mulib_asn1_oer_length_size(n);
    if ((!p && n) || n>SIZE_MAX-h || !mulib_schemawire_can_write(w,n+h)) return 0;
    if (n) memmove(w->data+w->offset+h,p,n);
    if (!mulib_asn1_oer_length_write(w,n)) return 0;
    w->offset+=n; return 1;
}
static inline int mulib_asn1_oer_integer_read(mulib_schemawire_reader_t *r,int64_t *out)
{
    if (!r || !out) return 0;
    mulib_schemawire_reader_t c=*r; mulib_schemawire_span_t s; int64_t v;
    if (!mulib_asn1_oer_bytes_read(&c,&s) || !s.length || s.length>8 ||
        (s.length>1 && ((s.data[0]==0 && !(s.data[1]&128)) ||
                        (s.data[0]==255 && (s.data[1]&128))))) return 0;
    mulib_schemawire_reader_t inner={s.data,s.length,0};
    if (!mulib_schemawire_sint_read(&inner,(unsigned)s.length,1,&v)) return 0;
    *r=c; *out=v; return 1;
}
static inline int mulib_asn1_oer_integer_write(mulib_schemawire_writer_t *w,int64_t v)
{
    unsigned char bytes[8]; mulib_schemawire_writer_t b={bytes,sizeof(bytes),0};
    unsigned n=mulib_ber_integer_bytes(v);
    return mulib_schemawire_sint_write(&b,n,1,v) && mulib_asn1_oer_bytes_write(w,bytes,n);
}
static inline int mulib_asn1_oer_bool_read(mulib_schemawire_reader_t *r,int *out)
{
    if (!out || !mulib_schemawire_can_read(r,1)) return 0;
    unsigned char c=r->data[r->offset];
    if (c!=0 && c!=255) return 0;
    r->offset++; *out=c!=0; return 1;
}
static inline int mulib_asn1_oer_bool_write(mulib_schemawire_writer_t *w,int v)
{ return (v==0 || v==1) && mulib_schemawire_uint_write(w,1,1,v?255:0); }
#endif
