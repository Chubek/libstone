/* Compile from millstone:
 * cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-data-exchange-envelopes.c -lm -o /tmp/exchange-envelope-test
 * Add -DMULIB_TEST_COSE_OPENSSL -lcrypto for real Ed25519 Sign1 callback tests.
 */
#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_JSON
#define MULIB_IMPL_INET4
#define MULIB_IMPL_INET6
#define MULIB_IMPL_URI
#define MULIB_IMPL_BASE64
#define MULIB_IMPL_SECRET_CORE
#define MULIB_IMPL_SECRET_CODEC
#define MULIB_IMPL_SECRET_CRYPTO
#define MULIB_IMPL_SECRET_CRYPTO_NATIVE
#define MULIB_IMPL_ENTROPY
#define MULIB_IMPL_AUTHCRYPTO
#define MULIB_IMPL_SHA
#define MULIB_IMPL_HKDF
#define MULIB_IMPL_AES_GCM
#define MULIB_IMPL_CRC32
#define MULIB_IMPL_DATA_ENVELOPE
#define MULIB_IMPL_NETSTRINGS
#define MULIB_IMPL_COBS
#define MULIB_IMPL_JSON_SEQ
#define MULIB_IMPL_CBOR_SEQ
#define MULIB_IMPL_MIME_MULTIPART
#define MULIB_IMPL_CLOUDEVENTS
#define MULIB_IMPL_JSONRPC_ENVELOPE
#define MULIB_IMPL_JOSE
#define MULIB_IMPL_COSE
#include "mulib-data-envelope.h"
#include "mulib-netstrings.h"
#include "mulib-cobs.h"
#include "mulib-json-seq.h"
#include "mulib-cbor-seq.h"
#include "mulib-mime-multipart.h"
#include "mulib-cloudevents.h"
#include "mulib-jsonrpc-envelope.h"
#include "mulib-jose.h"
#include "mulib-cose.h"
#include "mulib-secret-crypto-native.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef MULIB_TEST_COSE_OPENSSL
#include <openssl/evp.h>
#define MULIB_IMPL_SECRET_CRYPTO_OPENSSL
#include "mulib-secret-crypto-openssl.h"
#endif
#define LIT(s) (s), sizeof(s)-1
static mulib_sc_view view(const void *p,size_t n)
{ mulib_sc_view v={(const unsigned char *)p,n}; return v; }
static int hex_eq(const void *p,size_t n,const char *s)
{
    static const char digits[]="0123456789abcdef";
    const unsigned char *b=(const unsigned char *)p;
    if(strlen(s)!=2*n)return 0;
    for(size_t i=0;i<n;++i)if(s[2*i]!=digits[b[i]>>4]||s[2*i+1]!=digits[b[i]&15])return 0;
    return 1;
}
static mulib_envelope_slice slice(const void *p,size_t n)
{ mulib_envelope_slice s={(const unsigned char *)p,n}; return s; }
static int test_decode(void *ctx,mulib_envelope_slice enc,mulib_envelope_slice wire,
    unsigned char *out,size_t cap,size_t *w)
{
    (void)ctx;
    if(enc.length!=3||memcmp(enc.data,"rle",3))return -1;
    if(wire.length!=2||wire.data[0]!=cap)return 0;
    memset(out,wire.data[1],cap);*w=cap;return 1;
}
static void envelope(void)
{
    const unsigned char run[]={5,'x'};
    mulib_envelope e;memset(&e,0,sizeof e);
    e.version=1;e.format_id=slice(LIT("text"));e.schema_id=slice(LIT("v1"));
    e.correlation_id=slice(LIT("request-42"));e.content_type=slice(LIT("text/plain"));
    e.content_encoding=slice(LIT("rle"));e.body=slice(run,sizeof run);
    e.declared_wire_length=sizeof run;e.declared_decoded_length=5;
    mulib_envelope_header h={slice(LIT("trace")),slice(LIT("abc"))};
    e.headers=&h;e.header_count=1;
    unsigned char digest[32];size_t w=0;
    assert(mulib_envelope_digest(MULIB_ENVELOPE_INTEGRITY_SHA256,e.body,digest,sizeof digest,&w)&&w==32);
    e.integrity.kind=MULIB_ENVELOPE_INTEGRITY_SHA256;e.integrity.digest=slice(digest,w);
    mulib_buffer_t b;mulib_buffer_init(&b);mulib_envelope_slice value;
    assert(mulib_envelope_validate(&e,NULL)==1&&mulib_envelope_get_header(&e,"trace",&value)==1&&value.length==3);
    assert(mulib_envelope_check_integrity(&e)==1);
    assert(mulib_envelope_decode(&e,NULL,1,test_decode,NULL,&b)==1&&b.length==5&&!memcmp(b.data,"xxxxx",5));
    digest[0]^=1;assert(mulib_envelope_decode(&e,NULL,1,test_decode,NULL,&b)==-3&&b.length==5);
    digest[0]^=1;e.declared_decoded_length=9;
    assert(mulib_envelope_decode(&e,NULL,1,test_decode,NULL,&b)==-5&&b.length==5);
    mulib_envelope_limits l=mulib_envelope_default_limits();l.decoded_bytes=8;
    assert(mulib_envelope_decode(&e,&l,1,test_decode,NULL,&b)==-2&&b.length==5);
    e.declared_decoded_length=5;e.integrity.kind=MULIB_ENVELOPE_INTEGRITY_NONE;e.integrity.digest=slice(NULL,0);
    assert(mulib_envelope_check_integrity(&e)==2&&mulib_envelope_decode(&e,NULL,1,test_decode,NULL,&b)==-3);
    h.name=slice(LIT("content-encoding"));assert(mulib_envelope_validate(&e,NULL)==-1);
    mulib_buffer_free(&b);
}
static void framing(void)
{
    unsigned char src[1025],wire[1100],out[1025];
    const unsigned char *p=NULL;size_t n=999,w=999,u=999;
    memset(out,0xa5,sizeof out);
    assert(mulib_netstrings_write("hello",5,wire,sizeof wire,&w)==1&&w==8&&!memcmp(wire,"5:hello,",8));
    for(size_t i=0;i<w;++i)assert(mulib_netstrings_read(wire,i,10,&p,&n,&u)==0&&n==999&&u==999);
    assert(mulib_netstrings_read(wire,w,10,&p,&n,&u)==1&&n==5&&u==8&&!memcmp(p,"hello",5));
    assert(mulib_netstrings_read(LIT("05:hello,"),10,&p,&n,&u)==-1);
    assert(mulib_netstrings_read(LIT("9:hello,"),8,&p,&n,&u)==-2);
    assert(mulib_netstrings_read(LIT("5:hello!"),10,&p,&n,&u)==-1);
    assert(mulib_netstrings_write("a",1,out,3,&w)==-2&&out[0]==0xa5);
    assert(mulib_netstrings_read(LIT("0:,4:test,"),4,&p,&n,&u)==1&&n==0&&u==3);
    const unsigned char sample[]={0x11,0x22,0x00,0x33};
    assert(mulib_cobs_write(sample,sizeof sample,wire,sizeof wire,&w)==1);
    assert(w==6&&hex_eq(wire,w,"031122023300"));
    for(size_t len=0;len<=1024;++len){
        for(size_t i=0;i<len;++i)src[i]=(unsigned char)(i*31+len);
        for(unsigned mode=0;mode<3;++mode){
            if(mode==1)memset(src,1,len);
            if(mode==2)memset(src,0,len);
            assert(mulib_cobs_write(src,len,wire,sizeof wire,&w)==1&&w<=mulib_cobs_bound(len));
            assert(!memchr(wire,0,w-1)&&wire[w-1]==0);
            assert(mulib_cobs_read(wire,w,1024,out,sizeof out,&n,&u)==1&&n==len&&u==w&&!memcmp(src,out,len));
            assert(mulib_cobs_read(wire,w-1,1024,out,sizeof out,&n,&u)==0);
        }
    }
    const unsigned char bad[]={3,4,0};n=999;u=999;out[0]=0xa5;
    assert(mulib_cobs_read(bad,sizeof bad,100,out,sizeof out,&n,&u)==-1&&n==999&&u==999&&out[0]==0xa5);
    assert(mulib_cobs_read("\0",1,100,out,sizeof out,&n,&u)==-1);
}
static void sequences(void)
{
    mulib_json_seq_t s;mulib_json_t *v=NULL;mulib_buffer_t b;mulib_buffer_init(&b);
    const char seq[]="\036{\n\"x\":42\n}\n\036[null]\n";
    assert(mulib_json_seq_init(&s,MULIB_JSON_SEQ_RS,LIT(seq),64));
    assert(mulib_json_seq_next(&s,&v,NULL)==1&&mulib_json_numeric(mulib_json_get(v,"x"))==42);
    assert(mulib_json_seq_append(MULIB_JSON_SEQ_NDJSON,v,64,&b));mulib_json_destroy(v);
    assert(mulib_json_seq_next(&s,&v,NULL)==1&&mulib_json_size(v)==1);
    assert(mulib_json_seq_append(MULIB_JSON_SEQ_NDJSON,v,64,&b));mulib_json_destroy(v);
    assert(mulib_json_seq_next(&s,&v,NULL)==0);
    assert(b.length==sizeof("{\"x\":42}\n[null]\n")-1&&!memcmp(b.data,"{\"x\":42}\n[null]\n",b.length));
    assert(mulib_json_seq_init(&s,MULIB_JSON_SEQ_NDJSON,b.data,b.length,64));
    assert(mulib_json_seq_next(&s,&v,NULL)==1);mulib_json_destroy(v);
    assert(mulib_json_seq_next(&s,&v,NULL)==1);mulib_json_destroy(v);
    assert(mulib_json_seq_next(&s,&v,NULL)==0);
    mulib_buffer_free(&b);
    assert(mulib_json_seq_init(&s,MULIB_JSON_SEQ_RS,LIT("\03642"),64));
    assert(mulib_json_seq_next(&s,&v,NULL)==-1&&s.offset==0);
    assert(mulib_json_seq_init(&s,MULIB_JSON_SEQ_NDJSON,LIT("{\r\"x\":1}\n"),64));
    assert(mulib_json_seq_next(&s,&v,NULL)==-1&&s.offset==0);
    assert(mulib_json_seq_init(&s,MULIB_JSON_SEQ_NDJSON,LIT("42\r\n"),2));
    assert(mulib_json_seq_next(&s,&v,NULL)==1);mulib_json_destroy(v);
    const unsigned char cbor[]={0x18,42,0x9f,0x41,0,0x63,'a','b','c',0xff,0xf6};
    mulib_cbor_seq_t c;mulib_bin_item item;
    assert(mulib_cbor_seq_init(&c,cbor,sizeof cbor,32));
    assert(mulib_cbor_seq_next(&c,&item)==1&&item.number==42&&item.encoded.length==2);
    assert(mulib_cbor_seq_next(&c,&item)==1&&item.kind==MULIB_BIN_ARRAY&&item.encoded.length==8);
    assert(mulib_cbor_seq_append(&b,item.encoded.data,item.encoded.length,32)&&b.length==8);
    assert(mulib_cbor_seq_next(&c,&item)==1&&item.kind==MULIB_BIN_NULL);
    assert(mulib_cbor_seq_next(&c,&item)==0);
    assert(mulib_cbor_seq_init(&c,cbor+2,7,32)&&mulib_cbor_seq_next(&c,&item)==-1&&c.cursor.offset==0);
    assert(mulib_cbor_seq_init(&c,cbor+2,8,7)&&mulib_cbor_seq_next(&c,&item)==-1);
    mulib_buffer_free(&b);
}
static void mime(void)
{
    mulib_mime_multipart_t state;mulib_mime_multipart_part v;
    const unsigned char binary[]={1,0,2,13,10,3};
    mulib_mime_multipart_part p[2]={
        {(const unsigned char *)"Content-Type: application/octet-stream\r\n",40,binary,sizeof binary},
        {(const unsigned char *)"X-Test: a\r\n b\r\n",15,NULL,0}};
    p[0].header_length=strlen((const char *)p[0].headers);p[1].header_length=strlen((const char *)p[1].headers);
    mulib_buffer_t b;mulib_buffer_init(&b);
    assert(mulib_mime_multipart_write(&b,"test A",p,2,512));
    assert(mulib_mime_multipart_init(&state,"test A",b.data,b.length,512));
    assert(mulib_mime_multipart_next(&state,&v)==1&&v.header_length==p[0].header_length&&
        v.body_length==sizeof binary&&!memcmp(v.body,binary,sizeof binary));
    assert(mulib_mime_multipart_next(&state,&v)==1&&v.header_length==p[1].header_length&&!v.body_length);
    assert(mulib_mime_multipart_next(&state,&v)==0);
    assert(mulib_mime_multipart_init(&state,"test A",b.data,b.length,4)&&mulib_mime_multipart_next(&state,&v)==-2);
    p[1].body=(const unsigned char *)"--test A";p[1].body_length=8;size_t keep=b.length;
    assert(!mulib_mime_multipart_write(&b,"test A",p,2,512)&&b.length==keep);
    mulib_buffer_free(&b);
    const char message[]="Preamble\r\n--b\r\nX-Test: v\r\n\r\nhello\r\n--b--\r\nEpilogue";
    assert(mulib_mime_multipart_init(&state,"b",LIT(message),512));
    assert(mulib_mime_multipart_next(&state,&v)==1&&v.body_length==5&&!memcmp(v.body,"hello",5));
    assert(mulib_mime_multipart_next(&state,&v)==0);
}
static void cloud_rpc(void)
{
    const char ce[]="{\"specversion\":\"1.0\",\"id\":\"123\",\"source\":\"urn:example:test\",\"type\":\"example.created\","
        "\"time\":\"2024-02-29T23:59:59.1+02:00\",\"traceid\":\"abc\",\"data_base64\":\"YQBi\"}";
    mulib_json_t *v=NULL;mulib_cloudevents_view cv;
    unsigned char data[8];size_t n=0;
    assert(mulib_cloudevents_parse(LIT(ce),1024,&v)&&mulib_cloudevents_inspect(v,&cv));
    assert(mulib_cloudevents_binary(&cv,data,sizeof data,&n)&&n==3&&!memcmp(data,"a\0b",3));
    assert(mulib_json_set(v,"data",mulib_json_new(MULIB_JSON_NULL))&&!mulib_cloudevents_inspect(v,&cv));
    mulib_json_destroy(v);
    assert(!mulib_cloudevents_parse(LIT("{\"specversion\":\"1.0\",\"id\":\"el\",\"source\":\"!\",\"type\":\"x\",\"time\":\"2023-02-29T00:00:00Z\"}"),1024,&v));
    assert(!mulib_cloudevents_parse(LIT("{\"specversion\":\"1.0\",\"id\":\"old\",\"id\":\"new\",\"source\":\"/x\",\"type\":\"t\"}"),1024,&v));
    assert(!mulib_cloudevents_parse(LIT("{\"specversion\":\"1.0\",\"id\":\"x\",\"source\":\"/x\",\"type\":\"t\",\"datacontenttype\":\"application json\"}"),1024,&v));
    assert(mulib_cloudevents_parse(LIT("{\"specversion\":\"1.0\",\"id\":\"x\",\"source\":\"/x\",\"type\":\"t\",\"datacontenttype\":\"application/json; charset=utf-8\"}"),1024,&v));
    mulib_json_destroy(v);
    const char request[]="{\"jsonrpc\":\"2.0\",\"method\":\"add\",\"params\":[1,2],\"id\":\"x\"}";
    const char response[]="{\"jsonrpc\":\"2.0\",\"result\":3,\"id\":\"x\"}";
    mulib_json_t *a=mulib_json_parse(LIT(request),NULL),*b=mulib_json_parse(LIT(response),NULL);
    mulib_jsonrpc_message call,reply;
    assert(mulib_jsonrpc_message_inspect(a,&call)&&mulib_jsonrpc_message_inspect(b,&reply));
    assert(mulib_jsonrpc_message_matches(&call,&reply));
    assert(mulib_json_set(b,"error",mulib_json_new(MULIB_JSON_OBJECT))&&!mulib_jsonrpc_message_inspect(b,&reply));
    mulib_json_destroy(a);mulib_json_destroy(b);
}
#ifdef MULIB_TEST_COSE_OPENSSL
static int sign_cb(void *key,int64_t alg,mulib_sc_view message,unsigned char *sig,size_t cap,size_t *w)
{
    if(alg!=-8)return MULIB_SC_UNSUPPORTED;
    EVP_MD_CTX *ctx=EVP_MD_CTX_new();size_t len=cap;
    int ok=ctx&&EVP_DigestSignInit(ctx,NULL,NULL,NULL,(EVP_PKEY *)key)==1&&
        EVP_DigestSign(ctx,sig,&len,message.ptr,message.len)==1;
    EVP_MD_CTX_free(ctx);if(!ok)return MULIB_SC_IO;*w=len;return MULIB_SC_OK;
}
static int verify_cb(void *key,int64_t alg,mulib_sc_view message,mulib_sc_view sig)
{
    if(alg!=-8)return MULIB_SC_UNSUPPORTED;
    EVP_MD_CTX *ctx=EVP_MD_CTX_new();
    int ok=ctx&&EVP_DigestVerifyInit(ctx,NULL,NULL,NULL,(EVP_PKEY *)key)==1&&
        EVP_DigestVerify(ctx,sig.ptr,sig.len,message.ptr,message.len)==1;
    EVP_MD_CTX_free(ctx);return ok?MULIB_SC_OK:MULIB_SC_AUTH;
}
#endif
static void crypto(void)
{
    /* Wire bytes independently produced with Python hmac and cryptography
     * AESGCM/Ed25519 over RFC JWS/JWE and COSE structures. */
    unsigned char key[32],nonce[12];
    for(size_t i=0;i<32;++i)key[i]=(unsigned char)i;
    for(size_t i=0;i<12;++i)nonce[i]=(unsigned char)i;
    mulib_sc_view body=view(LIT("hello\0world")),aad=view(LIT("app"));
    const char jws[]="eyJhbGciOiJIUzI1NiJ9.aGVsbG8Ad29ybGQ.O0TIPGbLpP7uCOpQ9su_Tu9AFygaIA1cEznKf1UmF8o";
    const char jwe[]="eyJhbGciOiJkaXIiLCJlbmMiOiJBMTI4R0NNIn0..AAECAwQFBgcICQoL.-wnLogkbgDs5vgU.qxkmBPEW_xzGs-B4qPsxJw";
    mulib_scr_provider p;mulib_scr_native(&p);
    mulib_buffer_t wire,out;mulib_buffer_init(&wire);mulib_buffer_init(&out);
    assert(!mulib_jose_jws_sign(&p,MULIB_SCR_SHA256,view(key,32),body,&wire));
    assert(wire.length==sizeof jws-1&&!memcmp(wire.data,jws,wire.length));
    assert(!mulib_jose_jws_verify(&p,MULIB_SCR_SHA256,view(key,32),LIT(jws),&out)&&out.length==body.len&&!memcmp(out.data,body.ptr,body.len));
    wire.data[wire.length-3]^=1;size_t keep=out.length;
    assert(mulib_jose_jws_verify(&p,MULIB_SCR_SHA256,view(key,32),(char *)wire.data,wire.length,&out)!=0&&out.length==keep);
    wire.length=out.length=0;
    assert(!mulib_jose_jwe_seal(&p,MULIB_SCR_AES128_GCM,view(key,16),view(nonce,12),body,&wire));
    assert(wire.length==sizeof jwe-1&&!memcmp(wire.data,jwe,wire.length));
    assert(!mulib_jose_jwe_open(&p,MULIB_SCR_AES128_GCM,view(key,16),LIT(jwe),&out)&&out.length==body.len&&!memcmp(out.data,body.ptr,body.len));
    wire.data[wire.length-3]^=1;keep=out.length;
    assert(mulib_jose_jwe_open(&p,MULIB_SCR_AES128_GCM,view(key,16),(char *)wire.data,wire.length,&out)!=0&&out.length==keep);
    wire.length=out.length=0;
    assert(!mulib_cose_mac0_make(&p,MULIB_SCR_SHA256,view(key,32),aad,body,&wire));
    assert(hex_eq(wire.data,wire.length,"d18443a10105a04b68656c6c6f00776f726c645820c51c54c2277a469a377fb0589fa2e7bd1ca72446cd1b5c75c4649d752a2d5dd5"));
    assert(!mulib_cose_mac0_verify(&p,MULIB_SCR_SHA256,view(key,32),aad,wire.data,wire.length,&out)&&out.length==body.len);
    assert(!memcmp(out.data,body.ptr,body.len));
    keep=out.length;wire.data[wire.length-1]^=1;
    assert(mulib_cose_mac0_verify(&p,MULIB_SCR_SHA256,view(key,32),aad,wire.data,wire.length,&out)==MULIB_SC_AUTH&&out.length==keep);
    wire.length=out.length=0;
    assert(!mulib_cose_encrypt0_seal(&p,MULIB_SCR_AES128_GCM,view(key,16),view(nonce,12),aad,body,&wire));
    assert(hex_eq(wire.data,wire.length,"d08343a10101a1054c000102030405060708090a0b581bfb09cba2091b803b39be056854412132066ec20385544f6bd549d8"));
    assert(!mulib_cose_encrypt0_open(&p,MULIB_SCR_AES128_GCM,view(key,16),aad,wire.data,wire.length,&out)&&out.length==body.len);
    assert(!memcmp(out.data,body.ptr,body.len));
    keep=out.length;wire.data[wire.length-1]^=1;
    assert(mulib_cose_encrypt0_open(&p,MULIB_SCR_AES128_GCM,view(key,16),aad,wire.data,wire.length,&out)==MULIB_SC_AUTH&&out.length==keep);
#ifdef MULIB_TEST_COSE_OPENSSL
    wire.length=out.length=0;
    mulib_scr_provider ossl;mulib_scr_openssl(&ossl);
    nonce[0]^=1; /* independent nonce for this test */
    assert(!mulib_jose_jwe_seal(&ossl,MULIB_SCR_AES256_GCM,view(key,32),view(nonce,12),body,&wire));
    assert(!mulib_jose_jwe_open(&ossl,MULIB_SCR_AES256_GCM,view(key,32),(char *)wire.data,wire.length,&out)&&out.length==body.len&&!memcmp(out.data,body.ptr,body.len));
    wire.length=out.length=0;nonce[0]^=2;
    assert(!mulib_cose_encrypt0_seal(&ossl,MULIB_SCR_AES256_GCM,view(key,32),view(nonce,12),aad,body,&wire));
    assert(!mulib_cose_encrypt0_open(&ossl,MULIB_SCR_AES256_GCM,view(key,32),aad,wire.data,wire.length,&out)&&out.length==body.len&&!memcmp(out.data,body.ptr,body.len));
    wire.length=out.length=0;
    EVP_PKEY *k=EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519,NULL,key,32);assert(k);
    mulib_cose_signature_provider sp={k,sign_cb,verify_cb};
    assert(!mulib_cose_sign1_make(&sp,-8,aad,body,&wire));
    assert(hex_eq(wire.data,wire.length,"d28443a10127a04b68656c6c6f00776f726c645840a9cf7126bd538f4711ef133375f75fe3a7845967a2f89546c1022a5c0900281258842348c3a31b2764329b55fbe6c62d8e21a8c848b994b3713251cd331bd40d"));
    assert(!mulib_cose_sign1_verify(&sp,-8,aad,wire.data,wire.length,&out)&&out.length==body.len&&!memcmp(out.data,body.ptr,body.len));
    wire.data[wire.length-1]^=1;keep=out.length;
    assert(mulib_cose_sign1_verify(&sp,-8,aad,wire.data,wire.length,&out)==MULIB_SC_AUTH&&out.length==keep);
    EVP_PKEY_free(k);
#endif
    mulib_buffer_free(&wire);mulib_buffer_free(&out);
}
/* Deterministic malformed input smoke: bounded cursors and output contracts
 * are also exercised under ASan/UBSan. Not exhaustive fuzzing. */
static void malformed_inputs(void)
{
    uint32_t rng=UINT32_C(0xa6c12472);unsigned char raw[96],out[96];
    for(size_t round=0;round<4096;++round){
        size_t n=round%sizeof raw;
        for(size_t i=0;i<n;++i){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;raw[i]=(unsigned char)rng;}
        size_t w=0,u=0;const unsigned char *p;
        (void)mulib_netstrings_read(raw,n,sizeof raw,&p,&w,&u);
        (void)mulib_cobs_read(raw,n,sizeof raw,out,sizeof out,&w,&u);
        mulib_cbor_seq_t c;mulib_bin_item item;
        assert(mulib_cbor_seq_init(&c,raw,n,sizeof raw));
        while(mulib_cbor_seq_next(&c,&item)==1){}
        mulib_jose_compact compact;(void)mulib_jose_inspect((const char *)raw,n,&compact);
        mulib_cose_view cv;(void)mulib_cose_inspect(MULIB_COSE_MAC0,raw,n,&cv);
        mulib_mime_multipart_t mp;mulib_mime_multipart_part part;
        assert(mulib_mime_multipart_init(&mp,"b",raw,n,96));
        while(mulib_mime_multipart_next(&mp,&part)==1){}
        mulib_json_seq_t js;mulib_json_t *v;
        assert(mulib_json_seq_init(&js,MULIB_JSON_SEQ_NDJSON,raw,n,96));
        while(mulib_json_seq_next(&js,&v,NULL)==1)mulib_json_destroy(v);
    }
}
int main(void)
{
    envelope();framing();sequences();mime();cloud_rpc();crypto();malformed_inputs();
    puts("data-exchange envelopes: passed");
    return 0;
}
