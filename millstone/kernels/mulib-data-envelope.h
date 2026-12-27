/** @file mulib-data-envelope.h
 * @brief Transport-neutral logical exchange envelope with bounded decode,
 * metadata, content encoding, and independent body integrity checks.
 * No proprietary wire serialization: applications bind this view to their
 * chosen message/container format. Define MULIB_IMPL_DATA_ENVELOPE once,
 * plus BUFFER, UTF8, CRC32 and SHA implementations. */
#ifndef MULIB_DATA_ENVELOPE_H
#define MULIB_DATA_ENVELOPE_H
#include "mulib-buffer.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { const unsigned char *data; size_t length; } mulib_envelope_slice;
typedef struct { mulib_envelope_slice name,value; } mulib_envelope_header;
typedef enum {
    MULIB_ENVELOPE_INTEGRITY_NONE=0, MULIB_ENVELOPE_INTEGRITY_CRC32=1,
    MULIB_ENVELOPE_INTEGRITY_SHA256=2
} mulib_envelope_integrity_kind;
typedef struct {
    mulib_envelope_integrity_kind kind;
    mulib_envelope_slice digest; /* CRC32 big endian, SHA256 32 bytes */
} mulib_envelope_integrity;
typedef struct {
    unsigned version; /* nonzero logical format version */
    mulib_envelope_slice format_id; /* required format identifier */
    mulib_envelope_slice schema_id, correlation_id, content_type;
    mulib_envelope_slice content_encoding; /* empty or identity = raw */
    const mulib_envelope_header *headers; /* unique lower-case ASCII names */
    size_t header_count;
    mulib_envelope_slice body; /* borrowed encoded/compressed bytes */
    size_t declared_wire_length, declared_decoded_length;
    mulib_envelope_integrity integrity; /* over body only, not header */
} mulib_envelope;
typedef struct {
    size_t metadata_bytes, headers, wire_bytes, decoded_bytes;
} mulib_envelope_limits;
/* Zero fields use bounded defaults: 64 KiB metadata, 64 headers,
 * 16 MiB wire and 16 MiB decompressed bytes. */
mulib_envelope_limits mulib_envelope_default_limits(void);
/* 1 valid, -1 invalid, -2 size limit. Validation is structural only;
 * no digest comparison or application schema interpretation. */
int mulib_envelope_validate(const mulib_envelope *envelope,
    const mulib_envelope_limits *limits);
/* Borrow arbitrary extension value by exact case-sensitive name.
 * Returns 1 found, 0 absent, -1 invalid arguments. */
int mulib_envelope_get_header(const mulib_envelope *envelope,const char *name,
    mulib_envelope_slice *value);
/* Compute an unkeyed checksum/digest over the wire body. No message
 * authenticity claim. Returns 1 success, 0 invalid/capacity. */
int mulib_envelope_digest(mulib_envelope_integrity_kind kind,mulib_envelope_slice body,
    unsigned char *out,size_t cap,size_t *written);
/* Returns 2 absent integrity, 1 matches, 0 mismatch, -1 invalid.
 * A match is accidental-corruption detection, NOT authentication. */
int mulib_envelope_check_integrity(const mulib_envelope *envelope);
/* Trusted codec callback decodes exactly one complete compressed body to
 * cap bytes and reports exact decoded count. It must reject trailing junk
 * and enforce algorithm-specific budgets (e.g. codec memory/window limits).
 * Return 1 success, 0 malformed, -1 unsupported, -2 resource limit.
 * No implicit dynamic loading or compression guessing. */
typedef int (*mulib_envelope_decode_fn)(void *context,mulib_envelope_slice encoding,
    mulib_envelope_slice wire,unsigned char *decoded,size_t cap,size_t *written);
/* Validate metadata/length, verify body digest if present, optionally
 * require one, then decode using caller-selected callback or raw identity.
 * Appends only on complete success. 1 success, -1 invalid, -2 size limit,
 * -3 missing/mismatched checksum, -4 unsupported content codec,
 * -5 codec failure, -6 allocation failure. No authenticated-message claim. */
int mulib_envelope_decode(const mulib_envelope *envelope,
    const mulib_envelope_limits *limits,int require_integrity,
    mulib_envelope_decode_fn decode,void *context,mulib_buffer_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_DATA_ENVELOPE) && !defined(MULIB_DATA_ENVELOPE_IMPLEMENTED)
#define MULIB_DATA_ENVELOPE_IMPLEMENTED
#include "mulib-utf8.h"
#include "mulib-crc32.h"
#include "mulib-sha.h"
#include <stdlib.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
mulib_envelope_limits mulib_envelope_default_limits(void)
{
    mulib_envelope_limits l={65536,64,16u*1024u*1024u,16u*1024u*1024u};return l;
}
static mulib_envelope_limits mulib_env_limits_(const mulib_envelope_limits *in)
{
    mulib_envelope_limits l=mulib_envelope_default_limits();
    if(in){
        if(in->metadata_bytes)l.metadata_bytes=in->metadata_bytes;
        if(in->headers)l.headers=in->headers;
        if(in->wire_bytes)l.wire_bytes=in->wire_bytes;
        if(in->decoded_bytes)l.decoded_bytes=in->decoded_bytes;
    }
    return l;
}
static int mulib_env_slice_(mulib_envelope_slice x)
{return x.data||!x.length;}
static int mulib_env_same_(mulib_envelope_slice a,mulib_envelope_slice b)
{return a.length==b.length&&(!a.length||!memcmp(a.data,b.data,a.length));}
static int mulib_env_is_(mulib_envelope_slice a,const char *s)
{return a.length==strlen(s)&&(!a.length||!memcmp(a.data,s,a.length));}
static int mulib_env_identity_(mulib_envelope_slice a)
{return !a.length||mulib_env_is_(a,"identity");}
static int mulib_env_meta_(mulib_envelope_slice a)
{
    if(!mulib_env_slice_(a)||!mulib_utf8_validate(a.data,a.length))return 0;
    for(size_t i=0;i<a.length;++i)if(a.data[i]<32||a.data[i]==127)return 0;
    return 1;
}
static int mulib_env_token_(mulib_envelope_slice a,int lower)
{
    if(!a.length||!mulib_env_slice_(a))return 0;
    for(size_t i=0;i<a.length;++i){
        unsigned c=a.data[i];
        if(!((c>='a'&&c<='z')||(!lower&&c>='A'&&c<='Z')||
             (c>='0'&&c<='9')||(c&&strchr("!#$%&'*+-.^_`|~",(int)c))))return 0;
    }
    return 1;
}
static size_t mulib_env_digest_size_(mulib_envelope_integrity_kind k)
{return k==MULIB_ENVELOPE_INTEGRITY_CRC32?4u:k==MULIB_ENVELOPE_INTEGRITY_SHA256?32u:0u;}
static int mulib_env_reserved_(mulib_envelope_slice n)
{
    return mulib_env_is_(n,"version")||mulib_env_is_(n,"format-id")||
        mulib_env_is_(n,"schema-id")||mulib_env_is_(n,"correlation-id")||
        mulib_env_is_(n,"content-type")||mulib_env_is_(n,"content-encoding")||
        mulib_env_is_(n,"content-length")||mulib_env_is_(n,"decoded-length")||
        mulib_env_is_(n,"integrity");
}
int mulib_envelope_validate(const mulib_envelope *e,const mulib_envelope_limits *lim)
{
    if(!e||!e->version||!e->format_id.length||(!e->headers&&e->header_count)||
       !mulib_env_slice_(e->body)||!mulib_env_slice_(e->integrity.digest)||
       e->declared_wire_length!=e->body.length)return -1;
    mulib_envelope_limits l=mulib_env_limits_(lim);
    if(e->header_count>l.headers||e->body.length>l.wire_bytes||
       e->declared_decoded_length>l.decoded_bytes)return -2;
    mulib_envelope_slice a[]={e->format_id,e->schema_id,e->correlation_id,e->content_type,e->content_encoding};
    size_t budget=l.metadata_bytes;
    for(size_t i=0;i<sizeof a/sizeof a[0];++i){
        if(a[i].length>budget)return -2;
        budget-=a[i].length;
        if(!mulib_env_meta_(a[i]))return -1;
    }
    if(!mulib_env_token_(e->format_id,0)||
       (e->content_encoding.length&&!mulib_env_token_(e->content_encoding,1))||
       (mulib_env_identity_(e->content_encoding)&&e->body.length!=e->declared_decoded_length))return -1;
    size_t digest=mulib_env_digest_size_(e->integrity.kind);
    if((!digest&&e->integrity.kind!=MULIB_ENVELOPE_INTEGRITY_NONE)||e->integrity.digest.length!=digest)return -1;
    if(digest>budget)return -2;
    budget-=digest;
    for(size_t i=0;i<e->header_count;++i){
        const mulib_envelope_header *h=e->headers+i;
        if(h->name.length>budget)return -2;
        budget-=h->name.length;
        if(h->value.length>budget)return -2;
        budget-=h->value.length;
        if(!mulib_env_token_(h->name,1)||mulib_env_reserved_(h->name)||!mulib_env_meta_(h->value))return -1;
        for(size_t j=0;j<i;++j)if(mulib_env_same_(h->name,e->headers[j].name))return -1;
    }
    return 1;
}
int mulib_envelope_get_header(const mulib_envelope *e,const char *name,mulib_envelope_slice *out)
{
    if(!e||!name||!out||(!e->headers&&e->header_count))return -1;
    for(size_t i=0;i<e->header_count;++i){
        if(!mulib_env_slice_(e->headers[i].name)||!mulib_env_slice_(e->headers[i].value))return -1;
        if(mulib_env_is_(e->headers[i].name,name)){*out=e->headers[i].value;return 1;}
    }
    return 0;
}
int mulib_envelope_digest(mulib_envelope_integrity_kind kind,mulib_envelope_slice body,
    unsigned char *out,size_t cap,size_t *written)
{
    size_t n=mulib_env_digest_size_(kind);
    if(!written||!mulib_env_slice_(body)||(!n&&kind!=MULIB_ENVELOPE_INTEGRITY_NONE)||
       n>cap||(!out&&n))return 0;
    unsigned char digest[32];
    if(kind==MULIB_ENVELOPE_INTEGRITY_CRC32){
        uint32_t c=mulib_crc32(body.data,body.length);
        digest[0]=(unsigned char)(c>>24);digest[1]=(unsigned char)(c>>16);
        digest[2]=(unsigned char)(c>>8);digest[3]=(unsigned char)c;
    }else if(kind==MULIB_ENVELOPE_INTEGRITY_SHA256&&!mulib_sha256(body.data,body.length,digest))return 0;
    if(n)memcpy(out,digest,n);
    *written=n;return 1;
}
int mulib_envelope_check_integrity(const mulib_envelope *e)
{
    if(!e||!mulib_env_slice_(e->body)||!mulib_env_slice_(e->integrity.digest))return -1;
    unsigned char d[32];size_t n=0;
    if(!mulib_envelope_digest(e->integrity.kind,e->body,d,sizeof d,&n)||
       n!=e->integrity.digest.length)return -1;
    return !n?2:!memcmp(d,e->integrity.digest.data,n);
}
int mulib_envelope_decode(const mulib_envelope *e,const mulib_envelope_limits *lim,
    int require,mulib_envelope_decode_fn decode,void *context,mulib_buffer_t *out)
{
    if(!out)return -1;
    int r=mulib_envelope_validate(e,lim);
    if(r!=1)return r;
    r=mulib_envelope_check_integrity(e);
    if(r<=0||(require&&r!=1))return -3;
    if(mulib_env_identity_(e->content_encoding))
        return mulib_buffer_append(out,e->body.data,e->body.length)?1:-6;
    if(!decode)return -4;
    size_t len=e->declared_decoded_length,w=0;
    unsigned char *tmp=(unsigned char *)malloc(len?len:1);
    if(!tmp)return -6;
    r=decode(context,e->content_encoding,e->body,tmp,len,&w);
    if(r==1&&w==len)r=mulib_buffer_append(out,tmp,len)?1:-6;
    else if(r==-1)r=-4;
    else if(r!=-2)r=-5;
    free(tmp);return r;
}
#ifdef __cplusplus
}
#endif
#endif
