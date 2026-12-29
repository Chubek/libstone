/** @file mulib-ber.h
 * @brief ASN.1 X.690 BER tag/length/value parsing, DER/CER framing profiles.
 * Supports high-number tags and constructed indefinite BER/CER.
 * Canonical framing checks are NOT complete schema-level DER/CER validation.
 */
#ifndef MULIB_BER_H
#define MULIB_BER_H
#include "mulib-schemawire.h"

enum mulib_ber_mode { MULIB_BER=0, MULIB_BER_DER=1, MULIB_BER_CER=2 };
typedef struct mulib_ber_value {
    uint64_t tag;
    unsigned tag_class, constructed, indefinite;
    mulib_schemawire_span_t contents, encoded;
} mulib_ber_value_t;
/** Internal parser counts every visited TLV against budget; recursion capped
 * by caller (<=64). Definite constructed children likewise checked. */
static inline int mulib_ber_parse_(mulib_schemawire_reader_t *r,int mode,unsigned depth,size_t *budget,mulib_ber_value_t *out)
{
    size_t start=r->offset, body, end; uint64_t first,v,tag,n=0;
    mulib_ber_value_t x;
    if (!depth || !*budget || !mulib_schemawire_uint_read(r,1,1,&first)) return 0;
    --*budget;
    x.tag_class=(unsigned)(first>>6); x.constructed=(unsigned)((first>>5)&1); x.indefinite=0;
    tag=first&31;
    if (tag==31) {
        tag=0; unsigned groups=0;
        do {
            if (!mulib_schemawire_uint_read(r,1,1,&v) || (!groups && !(v&127)) ||
                tag>(UINT64_MAX>>7) || ++groups>10) return 0;
            tag=(tag<<7)|(v&127);
        } while(v&128);
        if (tag<31) return 0;
    }
    if (!x.tag_class && !tag) return 0; /* EOC only consumed by parent. */
    x.tag=tag;
    if (!mulib_schemawire_uint_read(r,1,1,&v)) return 0;
    if (v==128) {
        if (!x.constructed || mode==MULIB_BER_DER) return 0;
        x.indefinite=1;
    } else if (v&128) {
        unsigned count=(unsigned)(v&127);
        if (count==127 || !mulib_schemawire_can_read(r,count) ||
            (mode!=MULIB_BER && !r->data[r->offset])) return 0;
        for (unsigned i=0;i<count;i++) {
            if (n>(UINT64_MAX>>8)) return 0;
            n=(n<<8)|r->data[r->offset++];
        }
        if (mode!=MULIB_BER && n<128) return 0;
    } else n=v;
    if (mode==MULIB_BER_CER && x.constructed && !x.indefinite) return 0;
    body=r->offset;
    if (x.indefinite) {
        for (;;) {
            if (!mulib_schemawire_can_read(r,2)) return 0;
            if (r->data[r->offset]==0 && r->data[r->offset+1]==0) break;
            mulib_ber_value_t child;
            if (!mulib_ber_parse_(r,mode,depth-1,budget,&child)) return 0;
        }
        end=r->offset; r->offset+=2;
    } else {
        if (n>SIZE_MAX || !mulib_schemawire_can_read(r,(size_t)n)) return 0;
        end=body+(size_t)n;
        if (x.constructed) {
            mulib_schemawire_reader_t c=*r;
            c.length=end;
            while(c.offset<end) {
                mulib_ber_value_t child;
                if (!mulib_ber_parse_(&c,mode,depth-1,budget,&child)) return 0;
            }
        }
        r->offset=end;
    }
    x.contents.data=r->data+body; x.contents.length=end-body;
    x.encoded.data=r->data+start; x.encoded.length=r->offset-start;
    if (!x.tag_class) {
        /* Universal BOOLEAN, INTEGER/ENUMERATED, NULL, BIT STRING.
         * Further schema-dependent canonical constraints left to caller. */
        const unsigned char *p=x.contents.data; size_t z=x.contents.length;
        if (tag==1 && (x.constructed || z!=1 ||
            (mode!=MULIB_BER && p[0]!=0 && p[0]!=255))) return 0;
        if ((tag==2 || tag==10) && (x.constructed || !z ||
            (z>1 && ((p[0]==0 && !(p[1]&128)) || (p[0]==255 && (p[1]&128)))))) return 0;
        if (tag==5 && (x.constructed || z)) return 0;
        if ((tag==16 || tag==17) && !x.constructed) return 0;
        if (tag==3 && !x.constructed) {
            if (!z || p[0]>7 || (z==1 && p[0]) ||
                (mode!=MULIB_BER && z>1 && (p[z-1]&((1u<<p[0])-1)))) return 0;
        }
        int string=tag==3 || tag==4 || tag==7 || tag==12 || (tag>=18 && tag<=22) ||
                   (tag>=25 && tag<=28) || tag==30;
        if (mode==MULIB_BER_DER && x.constructed && string) return 0;
        if (mode==MULIB_BER_CER && !x.constructed && string && z>1000) return 0;
    }
    *out=x; return 1;
}
static inline int mulib_ber_read(mulib_schemawire_reader_t *r,int mode,unsigned depth,size_t *budget,mulib_ber_value_t *out)
{
    if (!r || !budget || !out || depth>64 || mode<MULIB_BER || mode>MULIB_BER_CER) return 0;
    mulib_schemawire_reader_t c=*r; size_t b=*budget; mulib_ber_value_t v;
    if (!mulib_ber_parse_(&c,mode,depth,&b,&v)) return 0;
    *r=c; *budget=b; *out=v; return 1;
}
/** Write a TLV using minimal definite length and tag encodings, or an
 * indefinite constructed TLV with supplied encoded children and EOC. */
static inline int mulib_ber_write(mulib_schemawire_writer_t *w,unsigned cls,uint64_t tag,int constructed,int indefinite,const void *p,size_t n)
{
    if (cls>3 || (!cls && !tag) || (indefinite && !constructed) || (!p && n)) return 0;
    unsigned char hdr[2+10+sizeof(size_t)]; size_t h=1;
    hdr[0]=(unsigned char)((cls<<6)|(constructed?32:0)|(tag<31?tag:31));
    if (tag>=31) {
        unsigned char rev[10]; unsigned k=0;
        do { rev[k++]=(unsigned char)(tag&127); tag>>=7; } while(tag);
        while(k) { --k; hdr[h++]=(unsigned char)(rev[k]|(k?128:0)); }
    }
    if (indefinite) hdr[h++]=128;
    else if (n<128) hdr[h++]=(unsigned char)n;
    else {
        unsigned char rev[sizeof(size_t)]; unsigned k=0; size_t z=n;
        while(z) { rev[k++]=(unsigned char)z; z>>=8; }
        hdr[h++]=(unsigned char)(128|k); while(k) hdr[h++]=rev[--k];
    }
    size_t tail=indefinite?2:0;
    if (n>SIZE_MAX-h-tail || !mulib_schemawire_can_write(w,h+n+tail)) return 0;
    return mulib_schemawire_put(w,hdr,h) && mulib_schemawire_put(w,p,n)
        && (!tail || mulib_schemawire_uint_write(w,2,1,0));
}
/** Minimal two's complement signed INTEGER contents. */
static inline unsigned mulib_ber_integer_bytes(int64_t v)
{
    unsigned width=8;
    uint64_t raw=(uint64_t)v;
    while(width>1) {
        unsigned high=(unsigned)((raw>>(8*(width-1)))&255);
        unsigned next=(unsigned)((raw>>(8*(width-2)))&255);
        if ((high==0 && !(next&128)) || (high==255 && (next&128))) width--; else break;
    }
    return width;
}
static inline int mulib_ber_write_integer(mulib_schemawire_writer_t *w,int64_t v)
{
    unsigned char p[8]; mulib_schemawire_writer_t c={p,sizeof(p),0};
    unsigned n=mulib_ber_integer_bytes(v);
    return mulib_schemawire_sint_write(&c,n,1,v) && mulib_ber_write(w,0,2,0,0,p,n);
}
static inline int mulib_ber_read_integer(const mulib_ber_value_t *v,int64_t *out)
{
    if (!v || !out || v->tag_class || v->tag!=2 || v->constructed ||
        !v->contents.length || v->contents.length>8) return 0;
    mulib_schemawire_reader_t r={v->contents.data,v->contents.length,0};
    return mulib_schemawire_sint_read(&r,(unsigned)v->contents.length,1,out);
}
#endif
