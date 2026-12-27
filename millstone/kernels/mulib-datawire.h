/** @file mulib-datawire.h
 * @brief Allocation-free, checked exchange-wire cursor, integer, TLV and layout primitives.
 * C11/C++17; static inline, no implementation switches.
 */
#ifndef MULIB_DATAWIRE_H
#define MULIB_DATAWIRE_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum mulib_dw_status {
    MULIB_DW_OK = 0, MULIB_DW_INVALID = -1, MULIB_DW_TRUNCATED = -2,
    MULIB_DW_OVERFLOW = -3, MULIB_DW_NONCANONICAL = -4,
    MULIB_DW_SPACE = -5
} mulib_dw_status;
typedef struct mulib_dw_slice { const unsigned char *data; size_t size; } mulib_dw_slice;
typedef struct mulib_dw_reader { const unsigned char *data; size_t size, pos; } mulib_dw_reader;
typedef struct mulib_dw_writer { unsigned char *data; size_t size, pos; } mulib_dw_writer;

static inline int mulib_dw_reader_valid(const mulib_dw_reader *r)
{ return r && r->pos <= r->size && (r->data || !r->size); }
static inline int mulib_dw_writer_valid(const mulib_dw_writer *w)
{ return w && w->pos <= w->size && (w->data || !w->size); }
static inline mulib_dw_status mulib_dw_take(mulib_dw_reader *r, size_t n, mulib_dw_slice *out)
{
    if (!mulib_dw_reader_valid(r) || !out) return MULIB_DW_INVALID;
    if (n > r->size-r->pos) return MULIB_DW_TRUNCATED;
    out->data = r->data ? r->data+r->pos : NULL;
    out->size = n; r->pos += n; return MULIB_DW_OK;
}
static inline mulib_dw_status mulib_dw_put(mulib_dw_writer *w, const void *data, size_t n)
{
    if (!mulib_dw_writer_valid(w) || (!data && n)) return MULIB_DW_INVALID;
    if (n > w->size-w->pos) return MULIB_DW_SPACE;
    if (n) memmove(w->data+w->pos, data, n);
    w->pos += n; return MULIB_DW_OK;
}
/* Width 1..8, explicit byte order (big_endian=0 for little endian). */
static inline mulib_dw_status mulib_dw_uint(mulib_dw_reader *r, unsigned width, int big_endian, uint64_t *out)
{
    mulib_dw_slice s; uint64_t v=0; unsigned i; mulib_dw_status st;
    if (!out || !width || width>8) return MULIB_DW_INVALID;
    st=mulib_dw_take(r,width,&s); if (st) return st;
    for (i=0;i<width;++i) v |= (uint64_t)s.data[i] << (8*(big_endian?width-1-i:i));
    *out=v; return MULIB_DW_OK;
}
static inline mulib_dw_status mulib_dw_write_uint(mulib_dw_writer *w, unsigned width, int big_endian, uint64_t v)
{
    unsigned char b[8]; unsigned i;
    if (!width || width>8) return MULIB_DW_INVALID;
    if (width<8 && v>>(8*width)) return MULIB_DW_OVERFLOW;
    for (i=0;i<width;++i) b[i]=(unsigned char)(v>>(8*(big_endian?width-1-i:i)));
    return mulib_dw_put(w,b,width);
}
static inline size_t mulib_dw_uleb_size(uint64_t v)
{ size_t n=1; while (v>=128) {v>>=7; ++n;} return n; }
/* Transactional; minimal=1 rejects padded encodings. */
static inline mulib_dw_status mulib_dw_uleb(mulib_dw_reader *r, int minimal, uint64_t *out)
{
    uint64_t v=0; unsigned i; size_t p; unsigned char c;
    if (!mulib_dw_reader_valid(r) || !out) return MULIB_DW_INVALID;
    p=r->pos;
    for (i=0;i<10;++i) {
        if (p==r->size) return MULIB_DW_TRUNCATED;
        c=r->data[p++];
        if (i==9 && c>1) return MULIB_DW_OVERFLOW;
        v |= (uint64_t)(c&127) << (7*i);
        if (!(c&128)) {
            if (minimal && mulib_dw_uleb_size(v)!=p-r->pos) return MULIB_DW_NONCANONICAL;
            r->pos=p; *out=v; return MULIB_DW_OK;
        }
    }
    return MULIB_DW_OVERFLOW;
}
static inline mulib_dw_status mulib_dw_write_uleb(mulib_dw_writer *w, uint64_t v)
{
    unsigned char b[10]; size_t n=0;
    do { b[n++]=(unsigned char)((v&127)|(v>=128?128:0)); v>>=7; } while(v);
    return mulib_dw_put(w,b,n);
}
static inline uint64_t mulib_dw_zigzag(int64_t v)
{ return v>=0 ? (uint64_t)v*2 : (uint64_t)(-(v+1))*2+1; }
static inline int64_t mulib_dw_unzigzag(uint64_t v)
{ return v&1 ? -(int64_t)(v>>1)-1 : (int64_t)(v>>1); }
/* Padding relative to cursor start; verify zero bytes when requested. */
static inline mulib_dw_status mulib_dw_align(mulib_dw_reader *r, size_t alignment, int zero)
{
    mulib_dw_reader t; mulib_dw_slice b; mulib_dw_status st; size_t n,i;
    if (!mulib_dw_reader_valid(r) || !alignment || (alignment&(alignment-1))) return MULIB_DW_INVALID;
    n=(alignment-(r->pos&(alignment-1)))&(alignment-1); t=*r;
    st=mulib_dw_take(&t,n,&b); if (st) return st;
    if (zero) for(i=0;i<n;++i) if(b.data[i]) return MULIB_DW_NONCANONICAL;
    *r=t; return MULIB_DW_OK;
}
static inline mulib_dw_status mulib_dw_write_align(mulib_dw_writer *w, size_t alignment)
{
    size_t n;
    if (!mulib_dw_writer_valid(w) || !alignment || (alignment&(alignment-1))) return MULIB_DW_INVALID;
    n=(alignment-(w->pos&(alignment-1)))&(alignment-1);
    if(n>w->size-w->pos) return MULIB_DW_SPACE;
    if(n) memset(w->data+w->pos,0,n);
    w->pos+=n; return MULIB_DW_OK;
}
/* Generic TLV profile: unsigned LEB128 tag, unsigned LEB128 length, payload.
 * This is a building block, not ASN.1 BER/Protobuf/etc. */
typedef struct mulib_dw_tlv { uint64_t tag; mulib_dw_slice value; } mulib_dw_tlv;
static inline mulib_dw_status mulib_dw_read_tlv(mulib_dw_reader *r, int minimal, size_t max_value, mulib_dw_tlv *out)
{
    mulib_dw_reader t; mulib_dw_tlv x; uint64_t length; mulib_dw_status st;
    if (!mulib_dw_reader_valid(r) || !out) return MULIB_DW_INVALID;
    t=*r; st=mulib_dw_uleb(&t,minimal,&x.tag); if(st) return st;
    st=mulib_dw_uleb(&t,minimal,&length); if(st) return st;
    if(length>max_value || length>SIZE_MAX) return MULIB_DW_OVERFLOW;
    st=mulib_dw_take(&t,(size_t)length,&x.value); if(st) return st;
    *out=x; *r=t; return MULIB_DW_OK;
}
static inline mulib_dw_status mulib_dw_write_tlv(mulib_dw_writer *w, uint64_t tag, mulib_dw_slice s)
{
    size_t hn;
    if(!mulib_dw_writer_valid(w) || (!s.data && s.size)) return MULIB_DW_INVALID;
    hn=mulib_dw_uleb_size(tag)+mulib_dw_uleb_size((uint64_t)s.size);
    if(hn>w->size-w->pos || s.size>w->size-w->pos-hn) return MULIB_DW_SPACE;
    /* Move payload first, so an input overlapping the output is valid. */
    if(s.size) memmove(w->data+w->pos+hn,s.data,s.size);
    (void)mulib_dw_write_uleb(w,tag);
    (void)mulib_dw_write_uleb(w,(uint64_t)s.size);
    w->pos+=s.size; return MULIB_DW_OK;
}
/* Offset table: n+1 monotonic offsets into a bounded payload. */
static inline mulib_dw_status mulib_dw_offsets(const uint64_t *offsets, size_t count, size_t bytes, int full)
{
    size_t i;
    if(!offsets || !count) return MULIB_DW_INVALID;
    if(full && (offsets[0]!=0 || offsets[count-1]!=bytes)) return MULIB_DW_NONCANONICAL;
    for(i=0;i<count;++i) if(offsets[i]>bytes || (i && offsets[i]<offsets[i-1])) return MULIB_DW_INVALID;
    return MULIB_DW_OK;
}
/* Arrow-style bit numbering (LSB first); a NULL bitmap is not implicit validity. */
static inline mulib_dw_status mulib_dw_bit(const unsigned char *b, size_t length, size_t index, int *out)
{
    if (!out || (!b && length)) return MULIB_DW_INVALID;
    if (index/8>=length) return MULIB_DW_TRUNCATED;
    *out=(b[index/8]>>(index%8))&1; return MULIB_DW_OK;
}
static inline mulib_dw_status mulib_dw_set_bit(unsigned char *b, size_t length, size_t index, int value)
{
    unsigned char mask;
    if ((!b && length) || (value!=0 && value!=1)) return MULIB_DW_INVALID;
    if (index/8>=length) return MULIB_DW_SPACE;
    mask=(unsigned char)(1u<<(index%8));
    b[index/8]=(unsigned char)(value ? (b[index/8]|mask):(b[index/8]&~mask)); return MULIB_DW_OK;
}
#ifdef __cplusplus
}
#endif
#endif
