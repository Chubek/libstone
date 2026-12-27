#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_SHA
#include "mulib-exchange-binary.h"
#include "mulib-exchange-json.h"
#include "mulib-exchange-canonical.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void roundtrip(const mulib_ex_codec *c,const unsigned char *p,size_t n)
{
    mulib_ex_node nodes[128]={{0}};unsigned char bytes[1024],out[1024],h1[32],h2[32];
    mulib_ex_arena a={nodes,128,0,bytes,sizeof bytes,0};
    mulib_ex_options o=mulib_ex_default_options();mulib_ex_view v;size_t len;unsigned f=1;
    assert(!mulib_ex_decode(c,p,n,&o,&a,&v,&f)&&!f);
    assert(!mulib_ex_fingerprint(v,&o.limits,h1));
    assert(!mulib_ex_encode(c,v,&o,out,sizeof out,&len,&f)&&!f);
    if(c==mulib_ex_cbor_codec())assert(mulib_cbor_native_validate(out,len));
    else assert(mulib_messagepack_native_validate(out,len));
    a.node_count=a.byte_count=0;
    assert(!mulib_ex_decode(c,out,len,&o,&a,&v,&f)&&!f);
    assert(!mulib_ex_fingerprint(v,&o.limits,h2)&&!memcmp(h1,h2,32));
}
int main(void)
{
    static const unsigned char cb[]={0x9f,0x1b,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
        0x3b,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xf9,0x7e,0x01,
        0x5f,0x41,0x00,0x41,0xff,0xff,0xc1,0x00,0xf7,0xa1,0x61,'x',0xf5,0xff};
    static const unsigned char mp[]={0x97,0xcf,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
        0xd3,0x80,0,0,0,0,0,0,0,0xca,0x7f,0xc0,0,1,0xc4,2,0,0xff,0xd4,0xff,0xfe,
        0x81,0xa1,'x',0xc3,0xc0};
    const mulib_ex_codec *json=mulib_ex_json_codec(),*cbor=mulib_ex_cbor_codec(),*msg=mulib_ex_msgpack_codec();
    static const char txt[]="{\"x\":42,\"y\":-2}";
    static const unsigned char cb1[]={0xa2,0x61,'x',0x18,42,0x61,'y',0x21};
    static const unsigned char mp1[]={0x82,0xa1,'x',42,0xa1,'y',0xfe};
    mulib_ex_node nodes[128]={{0}};unsigned char bytes[1024],out[1024],scratch[1024];
    mulib_ex_arena a={nodes,128,0,bytes,sizeof bytes,0};
    mulib_ex_options o=mulib_ex_default_options();size_t len=0;unsigned loss=0;mulib_ex_view v;size_t i;
    roundtrip(cbor,cb,sizeof cb);roundtrip(msg,mp,sizeof mp);
    assert(mulib_ex_transcode(json,cbor,(const unsigned char *)txt,sizeof txt-1,&o,&o,&a,scratch,sizeof scratch,out,sizeof out,&len,&loss)==MULIB_EX_LOSS);
    o.allowed_loss=MULIB_EX_LOSS_TYPE;
    assert(!mulib_ex_transcode(json,cbor,(const unsigned char *)txt,sizeof txt-1,&o,&o,&a,scratch,sizeof scratch,out,sizeof out,&len,&loss));
    assert(loss==MULIB_EX_LOSS_TYPE&&len==sizeof cb1&&!memcmp(out,cb1,len));
    assert(!mulib_ex_transcode(cbor,msg,cb1,sizeof cb1,&o,&o,&a,scratch,sizeof scratch,out,sizeof out,&len,&loss));
    assert(!loss&&len==sizeof mp1&&!memcmp(out,mp1,len));
    assert(!mulib_ex_transcode(msg,json,mp1,sizeof mp1,&o,&o,&a,scratch,sizeof scratch,out,sizeof out,&len,&loss));
    assert(loss==MULIB_EX_LOSS_TYPE&&len==sizeof txt-1&&!memcmp(out,txt,len));
    {static const unsigned char extreme[]={0x3b,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff};
     static const char lexeme[]="-18446744073709551616";
     assert(!mulib_ex_transcode(json,cbor,(const unsigned char *)lexeme,sizeof lexeme-1,&o,&o,&a,scratch,sizeof scratch,out,sizeof out,&len,&loss));
     assert(loss==MULIB_EX_LOSS_TYPE&&len==sizeof extreme&&!memcmp(out,extreme,len));
     assert(!mulib_ex_transcode(cbor,json,extreme,sizeof extreme,&o,&o,&a,scratch,sizeof scratch,out,sizeof out,&len,&loss));
     assert(loss==MULIB_EX_LOSS_TYPE&&len==sizeof lexeme-1&&!memcmp(out,lexeme,len));}
    for(i=0;i<sizeof cb;++i)assert(mulib_ex_decode(cbor,cb,i,&o,&a,&v,&loss)!=0);
    for(i=0;i<sizeof mp;++i)assert(mulib_ex_decode(msg,mp,i,&o,&a,&v,&loss)!=0);
    assert(a.node_count==0&&a.byte_count==0);
    {
        const mulib_ex_codec *codecs[]={json,cbor,msg};uint32_t state=0x78912345u;
        unsigned char random[64],hash1[32],hash2[32];size_t t,j,k,size;
        o.allowed_loss=0;
        for(t=0;t<5000;++t) {
            state=state*UINT32_C(1664525)+UINT32_C(1013904223);size=(size_t)(state%65);
            for(j=0;j<size;++j){state=state*UINT32_C(1664525)+UINT32_C(1013904223);random[j]=(unsigned char)(state>>24);}
            for(k=0;k<3;++k) {
                mulib_ex_status st=mulib_ex_decode(codecs[k],random,size,&o,&a,&v,&loss);
                if(st) {assert(!a.node_count&&!a.byte_count);continue;}
                assert(!loss&&!mulib_ex_fingerprint(v,&o.limits,hash1));
                assert(!mulib_ex_encode(codecs[k],v,&o,out,sizeof out,&len,&loss)&&!loss);
                a.node_count=a.byte_count=0;
                assert(!mulib_ex_decode(codecs[k],out,len,&o,&a,&v,&loss));
                assert(!mulib_ex_fingerprint(v,&o.limits,hash2)&&!memcmp(hash1,hash2,sizeof hash1));
                a.node_count=a.byte_count=0;
            }
        }
    }
    puts("exchange binary: ok (15000 hostile-input probes)");return 0;
}
