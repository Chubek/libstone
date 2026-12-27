#define MULIB_IMPL_UTF8
#define MULIB_IMPL_SHA
#include "mulib-datawire.h"
#include "mulib-exchange-events.h"
#include "mulib-exchange-json.h"
#include "mulib-exchange-canonical.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void wire(void)
{
    unsigned char b[64]={0};mulib_dw_writer w={b,sizeof b,0};mulib_dw_reader r;
    uint64_t x=0;mulib_dw_slice s;mulib_dw_tlv t;size_t p;int bit;
    assert(mulib_dw_write_uint(&w,3,1,0x123456)==0);
    assert(mulib_dw_write_uint(&w,2,0,0x9abc)==0);
    assert(mulib_dw_write_uleb(&w,UINT64_MAX)==0);
    assert(mulib_dw_write_align(&w,16)==0);
    s.data=(const unsigned char *)"abc";s.size=3;
    assert(mulib_dw_write_tlv(&w,128,s)==0);
    r.data=b;r.size=w.pos;r.pos=0;
    assert(mulib_dw_uint(&r,3,1,&x)==0 && x==0x123456);
    assert(mulib_dw_uint(&r,2,0,&x)==0 && x==0x9abc);
    assert(mulib_dw_uleb(&r,1,&x)==0 && x==UINT64_MAX);
    assert(mulib_dw_align(&r,16,1)==0);
    assert(mulib_dw_read_tlv(&r,1,3,&t)==0 && t.tag==128 && t.value.size==3 && !memcmp(t.value.data,"abc",3));
    assert(r.pos==r.size);p=r.pos;
    assert(mulib_dw_take(&r,1,&s)==MULIB_DW_TRUNCATED&&r.pos==p);
    b[0]=0x80;b[1]=0;r.pos=0;r.size=2;x=19;
    assert(mulib_dw_uleb(&r,1,&x)==MULIB_DW_NONCANONICAL&&r.pos==0&&x==19);
    assert(mulib_dw_uleb(&r,0,&x)==0&&x==0&&r.pos==2);
    memset(b,0xff,10);r.pos=0;r.size=10;
    assert(mulib_dw_uleb(&r,0,&x)==MULIB_DW_OVERFLOW&&r.pos==0);
    assert(mulib_dw_unzigzag(mulib_dw_zigzag(INT64_MIN))==INT64_MIN);
    assert(mulib_dw_unzigzag(mulib_dw_zigzag(INT64_MAX))==INT64_MAX);
    b[0]=0;assert(mulib_dw_set_bit(b,1,7,1)==0&&b[0]==128);
    assert(mulib_dw_bit(b,1,7,&bit)==0&&bit==1);
    {uint64_t offsets[]={0,0,5,7};assert(!mulib_dw_offsets(offsets,4,7,1));offsets[2]=8;assert(mulib_dw_offsets(offsets,4,7,0));}
    /* overlapping TLV emission, preflight failure keeps writer and bytes unchanged */
    memcpy(b,"abc",3);w.pos=0;w.size=5;s.data=b;s.size=3;
    assert(!mulib_dw_write_tlv(&w,1,s)&&w.pos==5&&!memcmp(b+2,"abc",3));
    assert(mulib_dw_write_tlv(&w,1,s)==MULIB_DW_SPACE&&w.pos==5);
}
static void typed(void)
{
    mulib_ex_node nodes[5]={{0}};mulib_ex_view v={nodes,5};mulib_ex_limits l=mulib_ex_default_limits();
    unsigned char a[32],b[32];mulib_ex_events it;mulib_ex_event event;int count=0,end_count=0;
    nodes[0].kind=MULIB_EX_ARRAY;nodes[0].children=2;
    nodes[1].kind=MULIB_EX_ANCHOR;nodes[1].u=7;nodes[1].children=1;
    nodes[2].kind=MULIB_EX_REFERENCE;nodes[2].u=7;
    nodes[3].kind=MULIB_EX_TAG;nodes[3].children=1;nodes[3].u=24;
    nodes[4].kind=MULIB_EX_BYTES;nodes[4].data=(const unsigned char *)"\0\xff";nodes[4].size=2;
    assert(mulib_ex_validate(v,&l,NULL)==0);
    assert(mulib_ex_events_init(&it,v,&l)==0);
    while(mulib_ex_events_next(&it,&event)==1){++count;if(event.kind==MULIB_EX_END)++end_count;}
    assert(count==8&&end_count==3);
    assert(mulib_ex_fingerprint(v,&l,a)==0);
    nodes[3].u=25;assert(mulib_ex_fingerprint(v,&l,b)==0&&memcmp(a,b,32));
    nodes[2].u=8;assert(mulib_ex_validate(v,&l,NULL)==MULIB_EX_INVALID);
    nodes[2].u=7;l.max_work=5;assert(mulib_ex_validate(v,&l,NULL)==MULIB_EX_LIMIT);
    l=mulib_ex_default_limits();l.max_depth=2;assert(mulib_ex_validate(v,&l,NULL)==MULIB_EX_LIMIT);
    {size_t pos=0;assert(mulib_ex_subtree(v,1,&pos)==0&&pos==3);}
    nodes[0].children=SIZE_MAX;{size_t pos=0;assert(mulib_ex_subtree(v,0,&pos)==MULIB_EX_INVALID);}
}
static void json(void)
{
    static const char in[]=" { \"x\":123456789012345678901234567890, \"x\": -0, \"s\":\"\\ud83d\\ude00\\u0000\",\"a\":[{},[]] } ";
    static const char expected[]="{\"x\":123456789012345678901234567890,\"x\":-0,\"s\":\"\xf0\x9f\x98\x80\\u0000\",\"a\":[{},[]]}";
    const mulib_ex_codec *codecs[2];mulib_ex_registry registry={codecs,0,2};
    const mulib_ex_codec *json_codec=mulib_ex_json_codec();
    mulib_ex_node nodes[64]={{0}};unsigned char arena_bytes[1024],output[256],scratch[256];
    mulib_ex_arena a={nodes,64,0,arena_bytes,sizeof arena_bytes,0};mulib_ex_view v;
    mulib_ex_options o=mulib_ex_default_options(); size_t n,i,previous; unsigned loss=99;
    assert(!mulib_ex_register(&registry,json_codec)&&mulib_ex_find(&registry,"json-exact")==json_codec);
    assert(mulib_ex_register(&registry,json_codec)==MULIB_EX_INVALID);
    assert(!mulib_ex_decode(json_codec,(const unsigned char *)in,strlen(in),&o,&a,&v,&loss)&&!loss);
    assert(v.nodes[0].kind==MULIB_EX_MAP&&v.nodes[0].children==8&&v.nodes[2].size==30);
    assert(!mulib_ex_encode(json_codec,v,&o,output,sizeof output,&n,&loss)&&n==sizeof expected-1&&!memcmp(output,expected,n));
    previous=a.node_count;
    assert(!mulib_ex_transcode(json_codec,json_codec,(const unsigned char *)in,strlen(in),&o,&o,&a,scratch,sizeof scratch,output,sizeof output,&n,&loss));
    assert(a.node_count==previous&&n==sizeof expected-1);
    memset(output,0x42,sizeof output);n=999;
    assert(mulib_ex_transcode(json_codec,json_codec,(const unsigned char *)in,strlen(in),&o,&o,&a,scratch,sizeof scratch,output,1,&n,&loss)==MULIB_EX_LIMIT);
    assert(n==999&&output[0]==0x42);
    {const char *bad[]={"[]x","[1,]","{\"x\":}","01","1e","-","\"\\ud800\"","\"\xc0\x80\"","\"a\n\"","true false",""};
      for(i=0;i<sizeof bad/sizeof bad[0];++i) {
        assert(mulib_ex_decode(json_codec,(const unsigned char *)bad[i],strlen(bad[i]),&o,&a,&v,&loss)==MULIB_EX_SYNTAX);
        assert(a.node_count==previous);
      }}
    {mulib_ex_node number={0};mulib_ex_view typed_v={&number,1};number.kind=MULIB_EX_U64;number.u=UINT64_MAX;
      assert(mulib_ex_encode(json_codec,typed_v,&o,output,sizeof output,&n,&loss)==MULIB_EX_LOSS);
      o.allowed_loss=MULIB_EX_LOSS_TYPE;
      assert(!mulib_ex_encode(json_codec,typed_v,&o,output,sizeof output,&n,&loss)&&loss==MULIB_EX_LOSS_TYPE);
      assert(n==20&&!memcmp(output,"18446744073709551615",20));
      number.kind=MULIB_EX_F64_BITS;assert(mulib_ex_encode(json_codec,typed_v,&o,output,sizeof output,&n,&loss)==MULIB_EX_UNSUPPORTED);}
    for(i=0;i<strlen(in);++i) {
        /* prefixes are invalid until the closing brace (trailing whitespace optional). */
        size_t old=a.node_count,oldbytes=a.byte_count;mulib_ex_status r=mulib_ex_decode(json_codec,(const unsigned char *)in,i,&o,&a,&v,&loss);
        assert(r!=0||i>=strlen(in)-1); a.node_count=old;a.byte_count=oldbytes; /* discard scratch */
    }
    assert(!mulib_ex_unregister(&registry,"json-exact")&&!mulib_ex_find(&registry,"json-exact"));
}
int main(void){wire();typed();json();puts("exchange core: ok");return 0;}
