/** @file mulib-cose.h
 * @brief RFC 9052/9053 COSE_Mac0, COSE_Encrypt0 and COSE_Sign1 profiles.
 * Define MULIB_IMPL_COSE, BUFFER, UTF8, SECRET_CORE, SECRET_CRYPTO once.
 * Sign1 uses caller-supplied trusted signature algorithm implementation. */
#ifndef MULIB_COSE_H
#define MULIB_COSE_H
#include "mulib-cbor-native.h"
#include "mulib-secret-crypto.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
    MULIB_COSE_ENCRYPT0=16, MULIB_COSE_MAC0=17, MULIB_COSE_SIGN1=18
} mulib_cose_kind;
typedef struct {
    mulib_cose_kind kind;
    int64_t algorithm;
    mulib_bin_slice protected_bytes, unprotected_map, payload, authenticator, iv;
} mulib_cose_view;
/* Inspect tagged or untagged expected structure (must be specified because
 * untagged Sign1 and Mac0 are ambiguous). BORROWED, NOT authenticated.
 * Inline definite lengths only, protected map exactly {1: int algorithm};
 * unprotected map allows only 4:kid (bstr) and, for Encrypt0, 5:iv (bstr).
 * Crit/partial IV/unprotected alg/detached payload not supported. */
int mulib_cose_inspect(mulib_cose_kind expected,const void *data,size_t length,
    mulib_cose_view *out);
/* COSE MAC0 with HMAC 256/256, 384/384, 512/512 (COSE labels 5,6,7).
 * Provider SHA selection explicit; key must be at least digest length.
 * External AAD is caller supplied, payload <=16 MiB. Output appends tagged
 * encoding; verify appends only authenticated payload. SC status codes. */
int mulib_cose_mac0_make(const mulib_scr_provider *provider,unsigned hash,
    mulib_sc_view key,mulib_sc_view aad,mulib_sc_view payload,mulib_buffer_t *out);
int mulib_cose_mac0_verify(const mulib_scr_provider *provider,unsigned expected_hash,
    mulib_sc_view key,mulib_sc_view aad,const void *data,size_t length,mulib_buffer_t *out);
/* COSE Encrypt0 AES-128/256-GCM (COSE labels 1,3), 12-byte nonce supplied
 * by caller (must be unique per key), authenticator appended to ciphertext.
 * External AAD is included in Enc_structure. Authenticated open only. */
int mulib_cose_encrypt0_seal(const mulib_scr_provider *provider,unsigned aead,
    mulib_sc_view key,mulib_sc_view nonce,mulib_sc_view aad,mulib_sc_view plaintext,mulib_buffer_t *out);
int mulib_cose_encrypt0_open(const mulib_scr_provider *provider,unsigned expected_aead,
    mulib_sc_view key,mulib_sc_view aad,const void *data,size_t length,mulib_buffer_t *out);
/* Algorithm-specific Sign1 callback must implement the specified COSE
 * algorithm and raw signature representation, returning MULIB_SC_OK only
 * on real success. Callbacks are trusted native code with caller key context.
 * Signature capacity <=8192. Expected algorithm pinned by caller for verify.
 * No signing algorithm is built in; no key discovery or trust-chain policy. */
typedef struct {
    void *context;
    int (*sign)(void *context,int64_t algorithm,mulib_sc_view to_sign,
        unsigned char *signature,size_t capacity,size_t *written);
    int (*verify)(void *context,int64_t algorithm,mulib_sc_view signed_bytes,
        mulib_sc_view signature);
} mulib_cose_signature_provider;
int mulib_cose_sign1_make(const mulib_cose_signature_provider *p,int64_t algorithm,
    mulib_sc_view aad,mulib_sc_view payload,mulib_buffer_t *out);
int mulib_cose_sign1_verify(const mulib_cose_signature_provider *p,int64_t expected_algorithm,
    mulib_sc_view aad,const void *data,size_t length,mulib_buffer_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_COSE) && !defined(MULIB_COSE_IMPLEMENTED)
#define MULIB_COSE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_COSE_LIMIT_ ((size_t)16777216)
#define MULIB_COSE_HEADER_LIMIT_ ((size_t)4096)
#define MULIB_COSE_SIGNATURE_LIMIT_ ((size_t)8192)
static mulib_sc_view mulib_cose_view_(const void *p,size_t n)
{mulib_sc_view v={(const unsigned char *)p,n};return v;}
static mulib_sc_view mulib_cose_slice_(mulib_bin_slice s)
{return mulib_cose_view_(s.data,s.length);}
static int mulib_cose_definite_(const mulib_bin_item *i)
{return i->encoded.length && (i->encoded.data[0]&31)!=31;}
static int mulib_cose_int_(const mulib_bin_item *i,int64_t *v)
{
    if(i->number>INT64_MAX)return 0;
    if(i->kind==MULIB_BIN_UINT)*v=(int64_t)i->number;
    else if(i->kind==MULIB_BIN_NINT)*v= -1 - (int64_t)i->number;
    else return 0;
    return 1;
}
static int mulib_cose_headers_(mulib_cose_view *v,mulib_bin_item protected_item,mulib_bin_item unprotected)
{
    if(protected_item.kind!=MULIB_BIN_BYTES||!mulib_cose_definite_(&protected_item)||
        protected_item.payload.length>MULIB_COSE_HEADER_LIMIT_||
        unprotected.kind!=MULIB_BIN_MAP||!mulib_cose_definite_(&unprotected)||
        unprotected.encoded.length>MULIB_COSE_HEADER_LIMIT_)return 0;
    mulib_bin_cursor c=mulib_bin_cursor_make(protected_item.payload.data,protected_item.payload.length);
    mulib_bin_item map,k,x;
    if(!mulib_cbor_native_next(&c,&map)||!mulib_bin_exact(c)||map.kind!=MULIB_BIN_MAP||
        !mulib_cose_definite_(&map)||map.number!=1)return 0;
    c=mulib_bin_cursor_make(map.payload.data,map.payload.length);
    if(!mulib_cbor_native_next(&c,&k)||k.kind!=MULIB_BIN_UINT||k.number!=1||
       !mulib_cbor_native_next(&c,&x)||!mulib_bin_exact(c)||!mulib_cose_int_(&x,&v->algorithm))return 0;
    c=mulib_bin_cursor_make(unprotected.payload.data,unprotected.payload.length);
    int kid=0,iv=0;
    while(mulib_bin_remaining(&c)){
        if(!mulib_cbor_native_next(&c,&k)||k.kind!=MULIB_BIN_UINT||
           !mulib_cbor_native_next(&c,&x)||x.kind!=MULIB_BIN_BYTES||!mulib_cose_definite_(&x))return 0;
        if(k.number==4&&!kid)kid=1;
        else if(k.number==5&&!iv&&v->kind==MULIB_COSE_ENCRYPT0){
            iv=1;v->iv=x.payload;
        }else return 0;
    }
    v->protected_bytes=protected_item.payload;v->unprotected_map=unprotected.encoded;
    return v->kind!=MULIB_COSE_ENCRYPT0||(iv&&v->iv.length==12);
}
int mulib_cose_inspect(mulib_cose_kind kind,const void *data,size_t n,mulib_cose_view *out)
{
    if(!out||!data||!n||n>MULIB_COSE_LIMIT_+MULIB_COSE_HEADER_LIMIT_*2+MULIB_COSE_SIGNATURE_LIMIT_+128||
        (kind!=MULIB_COSE_ENCRYPT0&&kind!=MULIB_COSE_MAC0&&kind!=MULIB_COSE_SIGN1))return 0;
    mulib_cose_view v;memset(&v,0,sizeof v);v.kind=kind;
    mulib_bin_cursor c=mulib_bin_cursor_make(data,n);mulib_bin_item a,p,u,m,tag;
    if(!mulib_cbor_native_next(&c,&a)||!mulib_bin_exact(c))return 0;
    if(a.kind==MULIB_BIN_TAG){
        if(a.number!=(uint64_t)kind)return 0;
        c=mulib_bin_cursor_make(a.payload.data,a.payload.length);
        if(!mulib_cbor_native_next(&c,&a)||!mulib_bin_exact(c))return 0;
    }
    if(a.kind!=MULIB_BIN_ARRAY||!mulib_cose_definite_(&a)||
       a.number!=(kind==MULIB_COSE_ENCRYPT0?3u:4u))return 0;
    c=mulib_bin_cursor_make(a.payload.data,a.payload.length);
    if(!mulib_cbor_native_next(&c,&p)||!mulib_cbor_native_next(&c,&u)||
       !mulib_cbor_native_next(&c,&m)||m.kind!=MULIB_BIN_BYTES||!mulib_cose_definite_(&m)||
       !mulib_cose_headers_(&v,p,u))return 0;
    if(m.payload.length>MULIB_COSE_LIMIT_+(kind==MULIB_COSE_ENCRYPT0?16u:0u))return 0;
    if(kind!=MULIB_COSE_ENCRYPT0){
        if(!mulib_cbor_native_next(&c,&tag)||tag.kind!=MULIB_BIN_BYTES||!mulib_cose_definite_(&tag)||
           !tag.payload.length||tag.payload.length>MULIB_COSE_SIGNATURE_LIMIT_)return 0;
        v.authenticator=tag.payload;
    }else if(m.payload.length<16)return 0;
    if(!mulib_bin_exact(c))return 0;
    v.payload=m.payload;*out=v;return 1;
}
static int mulib_cose_put_int_(mulib_buffer_t *b,int64_t v)
{return v>=0?mulib_cbor_native_put_head(b,0,(uint64_t)v):mulib_cbor_native_put_head(b,1,(uint64_t)(-(v+1)));}
static int mulib_cose_protected_(mulib_buffer_t *b,int64_t alg)
{return mulib_cbor_native_put_head(b,5,1)&&mulib_cbor_native_put_head(b,0,1)&&mulib_cose_put_int_(b,alg);}
static int mulib_cose_bstr_(mulib_buffer_t *b,mulib_sc_view p)
{return mulib_cbor_native_put_string(b,0,p.ptr,p.len);}
static int mulib_cose_structure_(mulib_buffer_t *b,mulib_cose_kind kind,mulib_sc_view hdr,
    mulib_sc_view aad,mulib_sc_view body)
{
    const char *context=kind==MULIB_COSE_ENCRYPT0?"Encrypt0":kind==MULIB_COSE_MAC0?"MAC0":"Signature1";
    return mulib_cbor_native_put_head(b,4,kind==MULIB_COSE_ENCRYPT0?3u:4u)&&
        mulib_cbor_native_put_string(b,1,context,strlen(context))&&mulib_cose_bstr_(b,hdr)&&
        mulib_cose_bstr_(b,aad)&&(kind==MULIB_COSE_ENCRYPT0||mulib_cose_bstr_(b,body));
}
static int mulib_cose_pack_(mulib_buffer_t *b,mulib_cose_kind kind,mulib_sc_view hdr,
    mulib_sc_view iv,mulib_sc_view body,mulib_sc_view auth)
{
    return mulib_cbor_native_put_head(b,6,(uint64_t)kind)&&
        mulib_cbor_native_put_head(b,4,kind==MULIB_COSE_ENCRYPT0?3u:4u)&&mulib_cose_bstr_(b,hdr)&&
        mulib_cbor_native_put_head(b,5,kind==MULIB_COSE_ENCRYPT0?1u:0u)&&
        (kind!=MULIB_COSE_ENCRYPT0||(mulib_cbor_native_put_head(b,0,5)&&mulib_cose_bstr_(b,iv)))&&
        mulib_cose_bstr_(b,body)&&(kind==MULIB_COSE_ENCRYPT0||mulib_cose_bstr_(b,auth));
}
static int64_t mulib_cose_hash_(unsigned alg)
{return alg==MULIB_SCR_SHA256?5:alg==MULIB_SCR_SHA384?6:alg==MULIB_SCR_SHA512?7:0;}
static int64_t mulib_cose_aead_(unsigned alg)
{return alg==MULIB_SCR_AES128_GCM?1:alg==MULIB_SCR_AES256_GCM?3:0;}
static int mulib_cose_args_(mulib_sc_view aad,mulib_sc_view body,mulib_buffer_t *out)
{return out&&mulib_sc_view_ok(aad)&&mulib_sc_view_ok(body)&&aad.len<=MULIB_COSE_LIMIT_&&body.len<=MULIB_COSE_LIMIT_;}
int mulib_cose_mac0_make(const mulib_scr_provider *p,unsigned alg,mulib_sc_view key,
    mulib_sc_view aad,mulib_sc_view body,mulib_buffer_t *out)
{
    int64_t label=mulib_cose_hash_(alg);size_t dn=mulib_scr_digest_size(alg);
    if(!label||!key.ptr||key.len<dn||!mulib_cose_args_(aad,body,out))return MULIB_SC_INVALID;
    mulib_buffer_t h,b,msg;mulib_buffer_init(&h);mulib_buffer_init(&b);mulib_buffer_init(&msg);
    unsigned char mac[64];mulib_sc_view empty={NULL,0};
    int rc=MULIB_SC_NOMEM;
    if(mulib_cose_protected_(&h,label)&&mulib_cose_structure_(&msg,MULIB_COSE_MAC0,mulib_cose_view_(h.data,h.length),aad,body)){
        rc=mulib_scr_hmac(p,alg,key,mulib_cose_view_(msg.data,msg.length),mac,sizeof mac);
        if(!rc&&(!mulib_cose_pack_(&b,MULIB_COSE_MAC0,mulib_cose_view_(h.data,h.length),empty,body,mulib_cose_view_(mac,dn))||
            !mulib_buffer_append(out,b.data,b.length)))rc=MULIB_SC_NOMEM;
    }
    mulib_sc_wipe(mac,sizeof mac);mulib_buffer_free(&h);mulib_buffer_free(&b);mulib_buffer_free(&msg);
    return rc;
}
int mulib_cose_mac0_verify(const mulib_scr_provider *p,unsigned alg,mulib_sc_view key,
    mulib_sc_view aad,const void *data,size_t n,mulib_buffer_t *out)
{
    int64_t label=mulib_cose_hash_(alg);size_t dn=mulib_scr_digest_size(alg);mulib_cose_view v;
    if(!label||!key.ptr||key.len<dn||!mulib_cose_inspect(MULIB_COSE_MAC0,data,n,&v)||
       v.algorithm!=label||v.authenticator.length!=dn||!mulib_cose_args_(aad,mulib_cose_slice_(v.payload),out))return MULIB_SC_INVALID;
    mulib_buffer_t b;mulib_buffer_init(&b);unsigned char mac[64];
    int rc=MULIB_SC_NOMEM;
    if(mulib_cose_structure_(&b,v.kind,mulib_cose_slice_(v.protected_bytes),aad,mulib_cose_slice_(v.payload))){
        rc=mulib_scr_hmac(p,alg,key,mulib_cose_view_(b.data,b.length),mac,sizeof mac);
        if(!rc&&!mulib_sc_equal(mac,v.authenticator.data,dn))rc=MULIB_SC_AUTH;
        if(!rc&&!mulib_buffer_append(out,v.payload.data,v.payload.length))rc=MULIB_SC_NOMEM;
    }
    mulib_sc_wipe(mac,sizeof mac);mulib_buffer_free(&b);return rc;
}
int mulib_cose_encrypt0_seal(const mulib_scr_provider *p,unsigned alg,mulib_sc_view key,
    mulib_sc_view nonce,mulib_sc_view aad,mulib_sc_view plain,mulib_buffer_t *out)
{
    int64_t label=mulib_cose_aead_(alg);
    if(!label||!key.ptr||key.len!=mulib_scr_key_size(alg)||!nonce.ptr||nonce.len!=12||
        !mulib_cose_args_(aad,plain,out))return MULIB_SC_INVALID;
    unsigned char *cipher=(unsigned char *)malloc(plain.len+16);
    if(!cipher)return MULIB_SC_NOMEM;
    mulib_sc_buf c={cipher,plain.len};mulib_sc_view empty={NULL,0};
    mulib_buffer_t h,b,msg;mulib_buffer_init(&h);mulib_buffer_init(&b);mulib_buffer_init(&msg);
    int rc=MULIB_SC_NOMEM;
    if(mulib_cose_protected_(&h,label)&&mulib_cose_structure_(&msg,MULIB_COSE_ENCRYPT0,mulib_cose_view_(h.data,h.length),aad,empty)){
        rc=mulib_scr_seal(p,alg,key,nonce,mulib_cose_view_(msg.data,msg.length),plain,c,cipher+plain.len);
        if(!rc&&(!mulib_cose_pack_(&b,MULIB_COSE_ENCRYPT0,mulib_cose_view_(h.data,h.length),nonce,
             mulib_cose_view_(cipher,plain.len+16),empty)||!mulib_buffer_append(out,b.data,b.length)))rc=MULIB_SC_NOMEM;
    }
    mulib_sc_wipe(cipher,plain.len+16);free(cipher);mulib_buffer_free(&h);mulib_buffer_free(&b);mulib_buffer_free(&msg);return rc;
}
int mulib_cose_encrypt0_open(const mulib_scr_provider *p,unsigned alg,mulib_sc_view key,
    mulib_sc_view aad,const void *data,size_t n,mulib_buffer_t *out)
{
    int64_t label=mulib_cose_aead_(alg);mulib_cose_view v;mulib_sc_view empty={NULL,0};
    if(!label||!key.ptr||key.len!=mulib_scr_key_size(alg)||!out||!mulib_sc_view_ok(aad)||aad.len>MULIB_COSE_LIMIT_||
        !mulib_cose_inspect(MULIB_COSE_ENCRYPT0,data,n,&v)||v.algorithm!=label)return MULIB_SC_INVALID;
    size_t len=v.payload.length-16;unsigned char *plain=(unsigned char *)malloc(len?len:1);
    if(!plain)return MULIB_SC_NOMEM;
    mulib_buffer_t b;mulib_buffer_init(&b);mulib_sc_buf dst={plain,len};int rc=MULIB_SC_NOMEM;
    if(mulib_cose_structure_(&b,v.kind,mulib_cose_slice_(v.protected_bytes),aad,empty)){
        rc=mulib_scr_open(p,alg,key,mulib_cose_slice_(v.iv),mulib_cose_view_(b.data,b.length),
            mulib_cose_view_(v.payload.data,len),v.payload.data+len,dst);
        if(!rc&&!mulib_buffer_append(out,plain,len))rc=MULIB_SC_NOMEM;
    }
    mulib_sc_wipe(plain,len);free(plain);mulib_buffer_free(&b);return rc;
}
int mulib_cose_sign1_make(const mulib_cose_signature_provider *p,int64_t alg,
    mulib_sc_view aad,mulib_sc_view body,mulib_buffer_t *out)
{
    if(!p||!p->sign||!alg||!mulib_cose_args_(aad,body,out))return MULIB_SC_INVALID;
    unsigned char sig[MULIB_COSE_SIGNATURE_LIMIT_];size_t n=0;mulib_sc_view empty={NULL,0};
    mulib_buffer_t h,b,msg;mulib_buffer_init(&h);mulib_buffer_init(&b);mulib_buffer_init(&msg);int rc=MULIB_SC_NOMEM;
    if(mulib_cose_protected_(&h,alg)&&mulib_cose_structure_(&msg,MULIB_COSE_SIGN1,mulib_cose_view_(h.data,h.length),aad,body)){
        rc=p->sign(p->context,alg,mulib_cose_view_(msg.data,msg.length),sig,sizeof sig,&n);
        if(rc>MULIB_SC_OK||rc<MULIB_SC_NOTFOUND)rc=MULIB_SC_IO;
        if(!rc&&(!n||n>sizeof sig))rc=MULIB_SC_INVALID;
        if(!rc&&(!mulib_cose_pack_(&b,MULIB_COSE_SIGN1,mulib_cose_view_(h.data,h.length),empty,body,mulib_cose_view_(sig,n))||
            !mulib_buffer_append(out,b.data,b.length)))rc=MULIB_SC_NOMEM;
    }
    mulib_sc_wipe(sig,sizeof sig);mulib_buffer_free(&h);mulib_buffer_free(&b);mulib_buffer_free(&msg);return rc;
}
int mulib_cose_sign1_verify(const mulib_cose_signature_provider *p,int64_t alg,
    mulib_sc_view aad,const void *data,size_t n,mulib_buffer_t *out)
{
    mulib_cose_view v;
    if(!p||!p->verify||!alg||!mulib_cose_inspect(MULIB_COSE_SIGN1,data,n,&v)||v.algorithm!=alg||
        !mulib_cose_args_(aad,mulib_cose_slice_(v.payload),out))return MULIB_SC_INVALID;
    mulib_buffer_t b;mulib_buffer_init(&b);int rc=MULIB_SC_NOMEM;
    if(mulib_cose_structure_(&b,v.kind,mulib_cose_slice_(v.protected_bytes),aad,mulib_cose_slice_(v.payload))){
        rc=p->verify(p->context,alg,mulib_cose_view_(b.data,b.length),mulib_cose_slice_(v.authenticator));
        if(rc>MULIB_SC_OK||rc<MULIB_SC_NOTFOUND)rc=MULIB_SC_IO;
        if(!rc&&!mulib_buffer_append(out,v.payload.data,v.payload.length))rc=MULIB_SC_NOMEM;
    }
    mulib_buffer_free(&b);return rc;
}
#ifdef __cplusplus
}
#endif
#endif
