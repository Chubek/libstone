/** @file mulib-jose.h
 * @brief JOSE compact JWS HMAC and direct-key JWE AES-GCM.
 * RFC7515/RFC7516/RFC7518 restricted profiles, provider-backed crypto.
 * Define MULIB_IMPL_JOSE and JSON/BUFFER/SECRET_CODEC/SECRET_CRYPTO/
 * SECRET_CORE dependencies in one C11 translation unit. */
#ifndef MULIB_JOSE_H
#define MULIB_JOSE_H
#include "mulib-json.h"
#include "mulib-buffer.h"
#include "mulib-secret-crypto.h"
#include "mulib-secret-codec.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { const char *data; size_t length; } mulib_jose_segment;
typedef struct {
    mulib_jose_segment segment[5];
    size_t count; /* 3=JWS, 5=JWE */
} mulib_jose_compact;
/* Syntax only: split canonical unpadded base64url segments. This does NOT
 * parse claims or authenticate anything. Maximum token length 24 MiB. */
int mulib_jose_inspect(const char *text,size_t length,mulib_jose_compact *out);
/* HMAC SHA-256, SHA-384, SHA-512 using the explicitly selected provider
 * algorithm and a key at least as long as its digest. Appends compact bytes
 * (no NUL). Verification permits only alg/typ/cty/kid string header entries;
 * no critical extensions, detached payload, "none", or b64=false.
 * Returns a MULIB_SC_* status. On failure verify leaves output untouched.
 * Max payload 16 MiB. Does not verify JWT/application claims. */
int mulib_jose_jws_sign(const mulib_scr_provider *provider,unsigned hash,
    mulib_sc_view key,mulib_sc_view payload,mulib_buffer_t *out);
int mulib_jose_jws_verify(const mulib_scr_provider *provider,unsigned expected_hash,
    mulib_sc_view key,const char *token,size_t length,mulib_buffer_t *payload);
/* Compact JWE, alg=dir, enc=A128GCM/A256GCM only. Keys must be 16/32 bytes
 * as appropriate, nonce exactly 12 bytes and UNIQUE per key (caller
 * responsibility). Protected header is authenticated as encoded bytes.
 * No encrypted key, compression, external AAD, or JSON serialization.
 * Open authenticates the ciphertext before appending plaintext. */
int mulib_jose_jwe_seal(const mulib_scr_provider *provider,unsigned aead,
    mulib_sc_view key,mulib_sc_view nonce,mulib_sc_view plaintext,mulib_buffer_t *out);
int mulib_jose_jwe_open(const mulib_scr_provider *provider,unsigned expected_aead,
    mulib_sc_view key,const char *token,size_t length,mulib_buffer_t *plaintext);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_JOSE) && !defined(MULIB_JOSE_IMPLEMENTED)
#define MULIB_JOSE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_JOSE_MAX_PAYLOAD_ ((size_t)16777216)
#define MULIB_JOSE_MAX_TOKEN_ ((size_t)25165824)
#define MULIB_JOSE_MAX_HEADER_ ((size_t)4096)
static int mulib_jose_b64val_(unsigned c)
{
    if(c>='A'&&c<='Z')return (int)(c-'A');
    if(c>='a'&&c<='z')return (int)(c-'a'+26);
    if(c>='0'&&c<='9')return (int)(c-'0'+52);
    return c=='-'?62:c=='_'?63:-1;
}
static int mulib_jose_b64valid_(const char *p,size_t n)
{
    if(n%4==1)return 0;
    int x=0;
    for(size_t i=0;i<n;++i)if((x=mulib_jose_b64val_((unsigned char)p[i]))<0)return 0;
    return n%4==2 ? !(x&15):n%4==3 ? !(x&3):1;
}
int mulib_jose_inspect(const char *s,size_t n,mulib_jose_compact *out)
{
    if(!s||!out||!n||n>MULIB_JOSE_MAX_TOKEN_)return 0;
    mulib_jose_compact v;memset(&v,0,sizeof v);
    size_t start=0;
    for(size_t i=0;i<=n;++i)if(i==n||s[i]=='.'){
        if(v.count==5||!mulib_jose_b64valid_(s+start,i-start))return 0;
        v.segment[v.count].data=s+start;v.segment[v.count++].length=i-start;
        start=i+1;
    }
    if((v.count!=3&&v.count!=5)||!v.segment[0].length)return 0;
    *out=v;return 1;
}
static mulib_sc_view mulib_jose_bytes_(const void *p,size_t n)
{ mulib_sc_view v={(const unsigned char *)p,n};return v; }
static size_t mulib_jose_decoded_size_(mulib_jose_segment seg)
{ return seg.length/4*3+seg.length%4*3/4; }
static int mulib_jose_decode_(mulib_jose_segment seg,unsigned char *p,size_t cap,size_t *w)
{ mulib_sc_buf out={p,cap};return mulib_scode_decode(MULIB_SCODE_BASE64URL,seg.data,seg.length,out,w); }
static int mulib_jose_append_b64_(mulib_buffer_t *b,const void *p,size_t n)
{
    if(n>MULIB_JOSE_MAX_PAYLOAD_)return MULIB_SC_LIMIT;
    size_t cap=n/3*4+(n%3*8+5)/6+1,w=0;
    char *s=(char *)malloc(cap);
    if(!s)return MULIB_SC_NOMEM;
    int rc=mulib_scode_encode(MULIB_SCODE_BASE64URL,mulib_jose_bytes_(p,n),s,cap,&w);
    if(!rc&&!mulib_buffer_append(b,s,w))rc=MULIB_SC_NOMEM;
    mulib_sc_wipe(s,cap);free(s);return rc;
}
static const char *mulib_jose_hs_(unsigned alg)
{
    return alg==MULIB_SCR_SHA256?"HS256":alg==MULIB_SCR_SHA384?"HS384":
        alg==MULIB_SCR_SHA512?"HS512":NULL;
}
static const char *mulib_jose_gcm_(unsigned alg)
{
    return alg==MULIB_SCR_AES128_GCM?"A128GCM":alg==MULIB_SCR_AES256_GCM?"A256GCM":NULL;
}
static int mulib_jose_equals_(const mulib_json_t *v,const char *s)
{size_t n;const char *p=mulib_json_text(v,&n);return p&&n==strlen(s)&&!memcmp(p,s,n);}
static int mulib_jose_name_(const char *k,size_t n,const char *s)
{return n==strlen(s)&&!memcmp(k,s,n);}
/* JSON's general object parser permits duplicate names. A strict JOSE header
 * has no nested values; count colons outside strings and compare member
 * count after parsing to reject duplicates (also escaped duplicates). */
static int mulib_jose_header_(mulib_jose_segment seg,const char *alg,const char *enc)
{
    unsigned char hdr[MULIB_JOSE_MAX_HEADER_];size_t n=0;
    if(mulib_jose_decode_(seg,hdr,sizeof hdr,&n)!=MULIB_SC_OK)return 0;
    mulib_json_t *v=mulib_json_parse((const char *)hdr,n,NULL);
    if(!v||mulib_json_typeof(v)!=MULIB_JSON_OBJECT){mulib_json_destroy(v);return 0;}
    size_t colon=0;int quoted=0;
    for(size_t i=0;i<n;++i){
        if(quoted && hdr[i]=='\\'){++i;continue;}
        if(hdr[i]=='"'){quoted=!quoted;continue;}
        if(!quoted&&hdr[i]==':')++colon;
    }
    int ok=colon==mulib_json_size(v)&&mulib_jose_equals_(mulib_json_get(v,"alg"),alg);
    if(enc)ok=ok&&mulib_jose_equals_(mulib_json_get(v,"enc"),enc);
    for(size_t i=0;ok&&i<mulib_json_size(v);++i){
        size_t klen,valn;const char *k=mulib_json_key(v,i,&klen);
        const char *val=mulib_json_text(mulib_json_at(v,i),&valn);
        if(!val||memchr(val,0,valn)||
            !(mulib_jose_name_(k,klen,"alg")||(enc&&mulib_jose_name_(k,klen,"enc"))||
              mulib_jose_name_(k,klen,"typ")||mulib_jose_name_(k,klen,"cty")||mulib_jose_name_(k,klen,"kid")))ok=0;
    }
    mulib_json_destroy(v);return ok;
}
int mulib_jose_jws_sign(const mulib_scr_provider *p,unsigned alg,mulib_sc_view key,
    mulib_sc_view payload,mulib_buffer_t *out)
{
    const char *a=mulib_jose_hs_(alg);size_t dn=mulib_scr_digest_size(alg);
    if(!a||!out||!key.ptr||key.len<dn||!mulib_sc_view_ok(payload))return MULIB_SC_INVALID;
    if(payload.len>MULIB_JOSE_MAX_PAYLOAD_)return MULIB_SC_LIMIT;
    const char *header=alg==MULIB_SCR_SHA256?"{\"alg\":\"HS256\"}":
        alg==MULIB_SCR_SHA384?"{\"alg\":\"HS384\"}":"{\"alg\":\"HS512\"}";
    mulib_buffer_t b;mulib_buffer_init(&b);unsigned char mac[64];
    int rc=mulib_jose_append_b64_(&b,header,strlen(header));
    if(!rc&&!mulib_buffer_append(&b,".",1))rc=MULIB_SC_NOMEM;
    if(!rc)rc=mulib_jose_append_b64_(&b,payload.ptr,payload.len);
    if(!rc)rc=mulib_scr_hmac(p,alg,key,mulib_jose_bytes_(b.data,b.length),mac,sizeof mac);
    if(!rc&&!mulib_buffer_append(&b,".",1))rc=MULIB_SC_NOMEM;
    if(!rc)rc=mulib_jose_append_b64_(&b,mac,dn);
    if(!rc&&!mulib_buffer_append(out,b.data,b.length))rc=MULIB_SC_NOMEM;
    mulib_sc_wipe(mac,sizeof mac);mulib_buffer_free(&b);return rc;
}
int mulib_jose_jws_verify(const mulib_scr_provider *p,unsigned alg,mulib_sc_view key,
    const char *token,size_t n,mulib_buffer_t *out)
{
    mulib_jose_compact c;const char *a=mulib_jose_hs_(alg);
    size_t dn=mulib_scr_digest_size(alg),w=0;
    unsigned char sig[64],mac[64];
    if(!a||!out||!key.ptr||key.len<dn||!mulib_jose_inspect(token,n,&c)||c.count!=3||
       !mulib_jose_header_(c.segment[0],a,NULL))return MULIB_SC_INVALID;
    size_t len=mulib_jose_decoded_size_(c.segment[1]);
    if(len>MULIB_JOSE_MAX_PAYLOAD_)return MULIB_SC_LIMIT;
    int rc=mulib_jose_decode_(c.segment[2],sig,sizeof sig,&w);
    if(!rc&&w!=dn)rc=MULIB_SC_INVALID;
    if(!rc)rc=mulib_scr_hmac(p,alg,key,mulib_jose_bytes_(token,c.segment[0].length+1+c.segment[1].length),mac,sizeof mac);
    if(!rc&&!mulib_sc_equal(sig,mac,dn))rc=MULIB_SC_AUTH;
    mulib_sc_wipe(sig,sizeof sig);mulib_sc_wipe(mac,sizeof mac);
    if(rc)return rc;
    unsigned char *body=(unsigned char *)malloc(len?len:1);
    if(!body)return MULIB_SC_NOMEM;
    rc=mulib_jose_decode_(c.segment[1],body,len,&w);
    if(!rc&&!mulib_buffer_append(out,body,w))rc=MULIB_SC_NOMEM;
    mulib_sc_wipe(body,len);free(body);return rc;
}
int mulib_jose_jwe_seal(const mulib_scr_provider *p,unsigned alg,mulib_sc_view key,
    mulib_sc_view nonce,mulib_sc_view plain,mulib_buffer_t *out)
{
    const char *a=mulib_jose_gcm_(alg);
    if(!a||!out||!key.ptr||key.len!=mulib_scr_key_size(alg)||
        !nonce.ptr||nonce.len!=12||!mulib_sc_view_ok(plain))return MULIB_SC_INVALID;
    if(plain.len>MULIB_JOSE_MAX_PAYLOAD_)return MULIB_SC_LIMIT;
    const char *header=alg==MULIB_SCR_AES128_GCM?"{\"alg\":\"dir\",\"enc\":\"A128GCM\"}":
        "{\"alg\":\"dir\",\"enc\":\"A256GCM\"}";
    unsigned char tag[16],*cipher=(unsigned char *)malloc(plain.len?plain.len:1);
    if(!cipher)return MULIB_SC_NOMEM;
    mulib_buffer_t b;mulib_buffer_init(&b);mulib_sc_buf dst={cipher,plain.len};
    int rc=mulib_jose_append_b64_(&b,header,strlen(header));
    if(!rc)rc=mulib_scr_seal(p,alg,key,nonce,mulib_jose_bytes_(b.data,b.length),plain,dst,tag);
    if(!rc&&!mulib_buffer_append(&b,"..",2))rc=MULIB_SC_NOMEM;
    if(!rc)rc=mulib_jose_append_b64_(&b,nonce.ptr,nonce.len);
    if(!rc&&!mulib_buffer_append(&b,".",1))rc=MULIB_SC_NOMEM;
    if(!rc)rc=mulib_jose_append_b64_(&b,cipher,plain.len);
    if(!rc&&!mulib_buffer_append(&b,".",1))rc=MULIB_SC_NOMEM;
    if(!rc)rc=mulib_jose_append_b64_(&b,tag,sizeof tag);
    if(!rc&&!mulib_buffer_append(out,b.data,b.length))rc=MULIB_SC_NOMEM;
    mulib_sc_wipe(tag,sizeof tag);mulib_sc_wipe(cipher,plain.len);free(cipher);
    mulib_buffer_free(&b);return rc;
}
int mulib_jose_jwe_open(const mulib_scr_provider *p,unsigned alg,mulib_sc_view key,
    const char *token,size_t n,mulib_buffer_t *out)
{
    mulib_jose_compact c;const char *a=mulib_jose_gcm_(alg);
    unsigned char nonce[12],tag[16];size_t w=0;
    if(!a||!out||!key.ptr||key.len!=mulib_scr_key_size(alg)||!mulib_jose_inspect(token,n,&c)||
       c.count!=5||c.segment[1].length||!mulib_jose_header_(c.segment[0],"dir",a)||
       mulib_jose_decode_(c.segment[2],nonce,sizeof nonce,&w)||w!=sizeof nonce||
       mulib_jose_decode_(c.segment[4],tag,sizeof tag,&w)||w!=sizeof tag)return MULIB_SC_INVALID;
    size_t len=mulib_jose_decoded_size_(c.segment[3]);
    if(len>MULIB_JOSE_MAX_PAYLOAD_)return MULIB_SC_LIMIT;
    unsigned char *cipher=(unsigned char *)malloc(len?len:1),*plain=(unsigned char *)malloc(len?len:1);
    if(!cipher||!plain){free(cipher);free(plain);return MULIB_SC_NOMEM;}
    int rc=mulib_jose_decode_(c.segment[3],cipher,len,&w);mulib_sc_buf dst={plain,len};
    if(!rc)rc=mulib_scr_open(p,alg,key,mulib_jose_bytes_(nonce,sizeof nonce),
        mulib_jose_bytes_(c.segment[0].data,c.segment[0].length),mulib_jose_bytes_(cipher,w),tag,dst);
    if(!rc&&!mulib_buffer_append(out,plain,w))rc=MULIB_SC_NOMEM;
    mulib_sc_wipe(plain,len);mulib_sc_wipe(cipher,len);free(plain);free(cipher);return rc;
}
#ifdef __cplusplus
}
#endif
#endif
