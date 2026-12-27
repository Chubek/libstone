/** @file mulib-asn1-xer.h
 * @brief ASN.1 basic XER primitive elements (INTEGER, BOOLEAN, OCTET STRING).
 * Exact plain ASCII element names and no namespaces, attributes or DTDs.
 * XML declaration/comments and schema-dependent extended XER unsupported.
 */
#ifndef MULIB_ASN1_XER_H
#define MULIB_ASN1_XER_H
#include "mulib-schemawire.h"

static inline int mulib_asn1_xer_name(const char *s,size_t *n)
{
    if (!s || !n) return 0;
    size_t i=0;
    for (;s[i];i++) {
        unsigned char c=(unsigned char)s[i];
        if (!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'||
              (i&&((c>='0'&&c<='9')||c=='-'||c=='.')))) return 0;
        if (i>=1024) return 0;
    }
    *n=i; return i!=0;
}
static inline int mulib_asn1_xer_unwrap(const char *name,const void *p,size_t n,mulib_schemawire_span_t *out)
{
    const unsigned char *s=(const unsigned char *)p; size_t k;
    if (!out || !s || !mulib_asn1_xer_name(name,&k) || n<2*k+5 ||
        s[0]!='<' || memcmp(s+1,name,k) || s[k+1]!='>' ||
        s[n-k-3]!='<' || s[n-k-2]!='/' || memcmp(s+n-k-1,name,k) || s[n-1]!='>') return 0;
    out->data=s+k+2; out->length=n-2*k-5; return 1;
}
static inline int mulib_asn1_xer_wrap(mulib_schemawire_writer_t *w,const char *name,const void *p,size_t n)
{
    size_t k;
    if ((!p && n) || !mulib_asn1_xer_name(name,&k) || n>SIZE_MAX-2*k-5 ||
        !mulib_schemawire_can_write(w,n+2*k+5)) return 0;
    return mulib_schemawire_put(w,"<",1) && mulib_schemawire_put(w,name,k) && mulib_schemawire_put(w,">",1)
        && mulib_schemawire_put(w,p,n) && mulib_schemawire_put(w,"</",2)
        && mulib_schemawire_put(w,name,k) && mulib_schemawire_put(w,">",1);
}
static inline int mulib_asn1_xer_integer_read(const char *name,const void *p,size_t n,int64_t *out)
{
    mulib_schemawire_span_t s;
    if (!out || !mulib_asn1_xer_unwrap(name,p,n,&s) || !s.length) return 0;
    size_t i=(s.data[0]=='-'||s.data[0]=='+')?1:0;
    int negative=s.data[0]=='-';
    uint64_t limit=(uint64_t)INT64_MAX+(unsigned)negative, v=0;
    if (i==s.length) return 0;
    for (;i<s.length;i++) {
        unsigned c=s.data[i];
        if (c<'0'||c>'9' || v>(limit-(c-'0'))/10) return 0;
        v=v*10+(c-'0');
    }
    *out=negative?(v?(-1-(int64_t)(v-1)):0):(int64_t)v; return 1;
}
static inline int mulib_asn1_xer_integer_write(mulib_schemawire_writer_t *w,const char *name,int64_t v)
{
    char s[21]; size_t i=sizeof(s);
    uint64_t u=v<0?(uint64_t)(-(v+1))+1:(uint64_t)v;
    do { s[--i]=(char)('0'+u%10); u/=10; } while(u);
    if (v<0) s[--i]='-';
    return mulib_asn1_xer_wrap(w,name,s+i,sizeof(s)-i);
}
static inline int mulib_asn1_xer_bool_read(const char *name,const void *p,size_t n,int *out)
{
    mulib_schemawire_span_t s;
    if (!out || !mulib_asn1_xer_unwrap(name,p,n,&s)) return 0;
    if (s.length==7 && !memcmp(s.data,"<true/>",7)) { *out=1; return 1; }
    if (s.length==8 && !memcmp(s.data,"<false/>",8)) { *out=0; return 1; }
    return 0;
}
static inline int mulib_asn1_xer_bool_write(mulib_schemawire_writer_t *w,const char *name,int v)
{
    return (v==0||v==1) && mulib_asn1_xer_wrap(w,name,v?"<true/>":"<false/>",v?7:8);
}
static inline int mulib_asn1_xer_hex_(unsigned c)
{
    if (c>='0'&&c<='9') return (int)c-'0';
    if (c>='A'&&c<='F') return (int)c-'A'+10;
    if (c>='a'&&c<='f') return (int)c-'a'+10;
    return -1;
}
static inline int mulib_asn1_xer_octets_read(const char *name,const void *p,size_t n,mulib_schemawire_writer_t *out)
{
    mulib_schemawire_span_t s;
    if (!mulib_asn1_xer_unwrap(name,p,n,&s)) return 0;
    size_t k=0;
    for(size_t i=0;i<s.length;i++) {
        unsigned c=s.data[i];
        if (c==' '||c=='\t'||c=='\r'||c=='\n') continue;
        if (mulib_asn1_xer_hex_(c)<0) return 0;
        k++;
    }
    if ((k&1)||!mulib_schemawire_can_write(out,k/2)) return 0;
    unsigned hi=0,even=1;
    for(size_t i=0;i<s.length;i++) {
        int c=mulib_asn1_xer_hex_(s.data[i]); if(c<0) continue;
        if(even) hi=(unsigned)c; else out->data[out->offset++]=(unsigned char)((hi<<4)|(unsigned)c);
        even=!even;
    }
    return 1;
}
static inline int mulib_asn1_xer_octets_write(mulib_schemawire_writer_t *w,const char *name,const void *p,size_t n)
{
    size_t k; const unsigned char *s=(const unsigned char *)p; const char *hex="0123456789ABCDEF";
    if ((!p&&n)||!mulib_asn1_xer_name(name,&k)||n>(SIZE_MAX-2*k-5)/2 ||
        !mulib_schemawire_can_write(w,2*n+2*k+5)) return 0;
    mulib_schemawire_put(w,"<",1); mulib_schemawire_put(w,name,k); mulib_schemawire_put(w,">",1);
    for(size_t i=0;i<n;i++) { w->data[w->offset++]=(unsigned char)hex[s[i]>>4]; w->data[w->offset++]=(unsigned char)hex[s[i]&15]; }
    return mulib_schemawire_put(w,"</",2)&&mulib_schemawire_put(w,name,k)&&mulib_schemawire_put(w,">",1);
}
#endif
