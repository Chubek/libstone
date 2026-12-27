/* Compile with: cc -std=c11 -Wall -Wextra -Werror -I millstone/kernels
 * millstone/tests/test-exchange-schema-wire.c -o /tmp/schemawire-test */
#ifndef SCHEMAWIRE_CONSUMER
#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_VARINT
#define MULIB_IMPL_PROTOBUF
#define MULIB_IMPL_BYCUTILS
#define MULIB_IMPL_FLATBUFFERS
#define MULIB_IMPL_DER
#endif
#include "mulib-avro.h"
#include "mulib-thrift-wire.h"
#include "mulib-ber.h"
#include "mulib-der.h"
#include "mulib-asn1-per.h"
#include "mulib-asn1-oer.h"
#include "mulib-asn1-xer.h"
#include "mulib-cdr.h"
#include "mulib-sbe.h"
#include "mulib-bond.h"
#include "mulib-etch.h"
#include "mulib-capnproto.h"
#include "mulib-protobuf.h"
#include "mulib-flatbuffers.h"
#include <assert.h>
#include <stdio.h>
#include <limits.h>

static void expect(mulib_schemawire_writer_t w,const unsigned char *p,size_t n)
{ assert(w.offset==n && !memcmp(w.data,p,n)); }
static mulib_schemawire_reader_t reader(const unsigned char *p,size_t n)
{ mulib_schemawire_reader_t r={p,n,0}; return r; }

static void avro(void)
{
    unsigned char b[128]; mulib_schemawire_writer_t w={b,sizeof(b),0};
    const unsigned char known[]={0x54,0x01,0x04,'a','b',0x01,0x00,0x00,0x80,0x3f,0x02,0x00};
    assert(mulib_avro_write_long(&w,42)&&mulib_avro_write_long(&w,-1)
        &&mulib_avro_write_bytes(&w,"ab",2,1)&&mulib_avro_write_bool(&w,1)
        &&mulib_avro_write_float_bits(&w,4,0x3f800000)&&mulib_avro_write_block(&w,1,0,0)
        &&mulib_avro_write_block(&w,0,0,0));
    expect(w,known,sizeof(known));
    mulib_schemawire_reader_t r=reader(b,w.offset); int64_t n; int truth; uint64_t bits;
    mulib_schemawire_span_t s; mulib_avro_block_t block;
    assert(mulib_avro_read_long(&r,&n)&&n==42&&mulib_avro_read_long(&r,&n)&&n==-1);
    assert(mulib_avro_read_bytes(&r,1,&s)&&s.length==2&&!memcmp(s.data,"ab",2));
    assert(mulib_avro_read_bool(&r,&truth)&&truth==1&&mulib_avro_read_float_bits(&r,4,&bits)&&bits==0x3f800000);
    assert(mulib_avro_read_block(&r,1,&block)&&block.count==1&&mulib_avro_read_block(&r,1,&block)&&!block.count);
    assert(r.offset==r.length);
    w.offset=0; assert(mulib_avro_write_long(&w,INT64_MIN)&&mulib_avro_write_long(&w,INT64_MAX));
    r=reader(b,w.offset);
    assert(mulib_avro_read_long(&r,&n)&&n==INT64_MIN&&mulib_avro_read_long(&r,&n)&&n==INT64_MAX);
    const unsigned char bad[]={0x04,'x'}; r=reader(bad,sizeof(bad));
    assert(!mulib_avro_read_bytes(&r,1,&s)&&r.offset==0);
}
static void thrift(void)
{
    unsigned char b[128]; mulib_schemawire_writer_t w={b,sizeof(b),0};
    const unsigned char binary[]={0x80,1,0,1,0,0,0,1,'f',0,0,0,42,8,0,1,0,0,0,42,0};
    assert(mulib_thrift_binary_message_write(&w,1,42,"f",1)
        &&mulib_thrift_binary_field_write(&w,8,1)&&mulib_schemawire_sint_write(&w,4,1,42)
        &&mulib_thrift_binary_field_write(&w,0,0));
    expect(w,binary,sizeof(binary));
    mulib_schemawire_reader_t r=reader(b,w.offset); mulib_thrift_message_t m;
    assert(mulib_thrift_binary_message_read(&r,&m)&&m.type==1&&m.sequence_id==42&&m.name.length==1);
    size_t budget=2;
    assert(mulib_thrift_binary_skip(&r,MULIB_THRIFT_STRUCT,2,&budget)&&!budget&&r.offset==r.length);
    w.offset=0;
    const unsigned char compact[]={0x82,0x21,0x2a,1,'f',0x15,0x54,0x11,0};
    assert(mulib_thrift_compact_message_write(&w,1,42,"f",1)&&mulib_thrift_compact_field_write(&w,5,0,1)
        &&mulib_schemawire_zig_write(&w,42)&&mulib_thrift_compact_field_write(&w,1,1,2)
        &&mulib_thrift_compact_field_write(&w,0,2,0));
    expect(w,compact,sizeof(compact)); r=reader(b,w.offset); mulib_thrift_field_t f; int64_t v;
    assert(mulib_thrift_compact_message_read(&r,&m)&&m.sequence_id==42);
    assert(mulib_thrift_compact_field_read(&r,0,&f)&&f.type==5&&f.id==1&&mulib_schemawire_zig_read(&r,&v)&&v==42);
    assert(mulib_thrift_compact_field_read(&r,1,&f)&&f.type==1&&f.id==2);
    assert(mulib_thrift_compact_field_read(&r,2,&f)&&!f.type&&r.offset==r.length);
    w.offset=0; mulib_thrift_collection_t coll;
    assert(mulib_thrift_compact_collection_write(&w,1,5,8,7));
    r=reader(b,w.offset); assert(mulib_thrift_compact_collection_read(&r,1,7,&coll)&&coll.count==7&&coll.key_type==5&&coll.value_type==8);
}
static void asn1(void)
{
    unsigned char b[128]={0}; mulib_schemawire_writer_t w={b,sizeof(b),0};
    const unsigned char der[]={2,2,0,128};
    assert(mulib_ber_write_integer(&w,128)); expect(w,der,sizeof(der));
    mulib_schemawire_reader_t r=reader(b,w.offset); size_t budget=10; mulib_ber_value_t v; int64_t i;
    assert(mulib_ber_read(&r,MULIB_BER_DER,4,&budget,&v)&&mulib_ber_read_integer(&v,&i)&&i==128);
    mulib_der_cursor_t c={b,w.offset,0}; mulib_der_value_t dv; uint32_t u;
    assert(mulib_der_next(&c,&dv)==1&&mulib_der_u32(&dv,&u)&&u==128);
    const unsigned char indefinite[]={0x30,0x80,2,1,1,0,0};
    w.offset=0; assert(mulib_ber_write(&w,0,16,1,1,indefinite+2,3)); expect(w,indefinite,sizeof(indefinite));
    r=reader(b,w.offset); budget=10;
    assert(mulib_ber_read(&r,MULIB_BER_CER,4,&budget,&v)&&v.indefinite&&v.contents.length==3&&budget==8);
    r=reader(b,w.offset); size_t prev=budget;
    assert(!mulib_ber_read(&r,MULIB_BER_DER,4,&budget,&v)&&r.offset==0&&budget==prev);
    const unsigned char high[]={0x9f,0x81,0x01,0};
    w.offset=0; assert(mulib_ber_write(&w,2,129,0,0,NULL,0)); expect(w,high,sizeof(high));
    r=reader(b,w.offset); assert(mulib_ber_read(&r,MULIB_BER,4,&budget,&v)&&v.tag==129&&v.tag_class==2);
    const unsigned char bad[]={2,2,0,1}; r=reader(bad,sizeof(bad));
    assert(!mulib_ber_read(&r,MULIB_BER_DER,4,&budget,&v)&&r.offset==0);
    memset(b,0,sizeof(b)); mulib_asn1_per_writer_t pw={b,sizeof(b)*8,0};
    assert(mulib_asn1_per_constrained_write(&pw,5,4)&&mulib_asn1_per_length_write(&pw,128));
    assert(pw.bit_offset==19&&b[0]==0x90&&b[1]==0x10&&b[2]==0);
    mulib_asn1_per_reader_t pr={b,pw.bit_offset,0}; uint64_t off; uint16_t len;
    assert(mulib_asn1_per_constrained_read(&pr,5,&off)&&off==4&&mulib_asn1_per_length_read(&pr,&len)&&len==128);
    w.offset=0; const unsigned char oer[]={2,0xff,0x7f,0xff};
    assert(mulib_asn1_oer_integer_write(&w,-129)&&mulib_asn1_oer_bool_write(&w,1)); expect(w,oer,sizeof(oer));
    r=reader(b,w.offset); int truth;
    assert(mulib_asn1_oer_integer_read(&r,&i)&&i==-129&&mulib_asn1_oer_bool_read(&r,&truth)&&truth);
    w.offset=0; assert(mulib_asn1_xer_integer_write(&w,"Number",INT64_MIN));
    const char *num="<Number>-9223372036854775808</Number>";
    expect(w,(const unsigned char *)num,strlen(num));
    assert(mulib_asn1_xer_integer_read("Number",b,w.offset,&i)&&i==INT64_MIN);
    w.offset=0; assert(mulib_asn1_xer_bool_write(&w,"flag",1)&&mulib_asn1_xer_bool_read("flag",b,w.offset,&truth)&&truth);
    w.offset=0; assert(mulib_asn1_xer_octets_write(&w,"bytes",high,sizeof(high)));
    unsigned char dst[8]; mulib_schemawire_writer_t dw={dst,sizeof(dst),0};
    assert(mulib_asn1_xer_octets_read("bytes",b,w.offset,&dw)); expect(dw,high,sizeof(high));
}
static void cdr_sbe(void)
{
    unsigned char b[128]; mulib_cdr_writer_t w; mulib_cdr_reader_t r; uint64_t v;
    const unsigned char cdr[]={0,1,0,0,0x7f,0,0,0,0x2a,0,0,0,3,0,0,0,'a','b',0};
    assert(mulib_cdr_begin(b,sizeof(b),0,&w)&&mulib_cdr_uint_write(&w,1,0x7f)
        &&mulib_cdr_uint_write(&w,4,42)&&mulib_cdr_bytes_write(&w,"ab",2,1));
    assert(mulib_cdr_encoded_size(&w)==sizeof(cdr)&&!memcmp(b,cdr,sizeof(cdr)));
    assert(mulib_cdr_open(b,sizeof(cdr),&r)&&mulib_cdr_uint_read(&r,1,&v)&&v==127
        &&mulib_cdr_uint_read(&r,4,&v)&&v==42);
    mulib_schemawire_span_t s; assert(mulib_cdr_bytes_read(&r,1,&s)&&s.length==2&&!memcmp(s.data,"ab",2));
    mulib_schemawire_writer_t sw={b,sizeof(b),0};
    mulib_sbe_header_t h={4,5,6,7}; mulib_sbe_group_t g={1,2};
    const unsigned char sbe[]={4,0,5,0,6,0,7,0,42,0,0,0,1,0,2,0,9,8,2,0,'x','y'};
    assert(mulib_sbe_header_write(&sw,0,&h)&&mulib_schemawire_uint_write(&sw,4,0,42)
        &&mulib_sbe_group_write(&sw,0,&g)&&mulib_schemawire_uint_write(&sw,1,0,9)
        &&mulib_schemawire_uint_write(&sw,1,0,8)&&mulib_sbe_vardata_write(&sw,2,0,"xy",2));
    expect(sw,sbe,sizeof(sbe)); mulib_schemawire_reader_t sr=reader(b,sw.offset); mulib_sbe_header_t read_h;
    assert(mulib_sbe_header_read(&sr,0,&read_h)&&read_h.template_id==5
        &&mulib_schemawire_take(&sr,read_h.block_length,&s)&&mulib_sbe_fixed_read(s,0,4,0,&v)&&v==42);
    assert(mulib_sbe_group_read(&sr,0,2,&g)&&g.count==2&&mulib_schemawire_take(&sr,2,&s)
        &&mulib_sbe_vardata_read(&sr,2,0,&s)&&s.length==2);
}
static void bond_etch(void)
{
    unsigned char b[128]; mulib_schemawire_writer_t w={b,sizeof(b),0};
    const unsigned char bond[]={0x43,0x42,2,0,0x30,0x54,0xd0,6,1,0xf0,0x2c,1,0x02,0x64,0};
    assert(mulib_bond_header_write(&w,2)&&mulib_bond_field_write(&w,MULIB_BOND_INT32,1)
        &&mulib_bond_int_write(&w,4,42)&&mulib_bond_field_write(&w,MULIB_BOND_INT32,6)
        &&mulib_bond_int_write(&w,4,-1)&&mulib_bond_field_write(&w,MULIB_BOND_INT32,300)
        &&mulib_bond_int_write(&w,4,1)&&mulib_bond_collection_write(&w,2,0,0,MULIB_BOND_UINT16,2)
        &&mulib_bond_field_write(&w,0,0));
    /* count 2 in upper bits of v2 header -> (2+1)<<5|4 = 0x64.
       The signed scalar 1 encoded 0x02. */
    const unsigned char bond_expected[]={0x43,0x42,2,0,0x30,0x54,0xd0,6,1,0xf0,0x2c,1,0x02,0x64,0};
    assert(sizeof(bond)==sizeof(bond_expected)); expect(w,bond_expected,sizeof(bond_expected));
    mulib_schemawire_reader_t r=reader(b,w.offset); unsigned version; mulib_bond_field_t field;
    int64_t i; mulib_bond_collection_t coll;
    assert(mulib_bond_header_read(&r,&version)&&version==2&&mulib_bond_field_read(&r,&field)&&field.id==1
        &&mulib_bond_int_read(&r,4,&i)&&i==42&&mulib_bond_field_read(&r,&field)&&field.id==6
        &&mulib_bond_int_read(&r,4,&i)&&i==-1&&mulib_bond_field_read(&r,&field)&&field.id==300
        &&mulib_bond_int_read(&r,4,&i)&&i==1&&mulib_bond_collection_read(&r,2,0,3,&coll)&&coll.count==2);
    w.offset=0; const unsigned char etch[]={0x2a,0xc0,0x84,0xbf,0x85,0,0x80,0x86,0,0,0x80,0,0x93,2,'a','b',0x92};
    assert(mulib_etch_int_write(&w,42)&&mulib_etch_int_write(&w,-64)&&mulib_etch_int_write(&w,-65)
        &&mulib_etch_int_write(&w,128)&&mulib_etch_int_write(&w,32768)
        &&mulib_etch_bytes_write(&w,1,"ab",2)&&mulib_etch_bytes_write(&w,1,NULL,0));
    expect(w,etch,sizeof(etch)); r=reader(b,w.offset);
    int64_t vals[]={42,-64,-65,128,32768};
    for(size_t j=0;j<sizeof(vals)/sizeof(vals[0]);j++) assert(mulib_etch_int_read(&r,&i)&&i==vals[j]);
    mulib_schemawire_span_t s; assert(mulib_etch_bytes_read(&r,1,&s)&&s.length==2&&mulib_etch_bytes_read(&r,1,&s)&&!s.length);
    unsigned char body[64]; mulib_schemawire_writer_t bw={body,sizeof(body),0};
    assert(mulib_etch_struct_write(&bw,1,0x12345678,1)&&mulib_etch_int_write(&bw,4)
        &&mulib_etch_int_write(&bw,42)&&mulib_schemawire_uint_write(&bw,1,1,MULIB_ETCH_NONE));
    w.offset=0; assert(mulib_etch_frame_write(&w,body,bw.offset));
    r=reader(b,w.offset); assert(mulib_etch_frame_read(&r,64,&s)&&s.length==bw.offset);
    r=reader(s.data,s.length); int32_t hash; uint32_t count;
    assert(mulib_etch_struct_read(&r,1,1,&hash,&count)&&hash==0x12345678&&count==1);
}
static void capnp(void)
{
    unsigned char raw[32]={0},b[64]; mulib_schemawire_writer_t sw={raw,sizeof(raw),0},w={b,sizeof(b),0}; uint64_t ptr;
    assert(mulib_capnproto_struct_pointer_word(0,1,1,&ptr)&&mulib_schemawire_uint_write(&sw,8,0,ptr)
        &&mulib_schemawire_uint_write(&sw,8,0,42)&&mulib_capnproto_list_pointer_word(0,2,3,&ptr)
        &&mulib_schemawire_uint_write(&sw,8,0,ptr)&&mulib_schemawire_put(&sw,"ab\0",3));
    mulib_capnproto_segment_t seg={raw,4};
    assert(mulib_capnproto_message_write(&w,&seg,1));
    const unsigned char fixture[]={0,0,0,0,4,0,0,0,0,0,0,0,1,0,1,0,42,0,0,0,0,0,0,0,1,0,0,0,0x1a,0,0,0,'a','b',0,0,0,0,0,0};
    expect(w,fixture,sizeof(fixture));
    mulib_schemawire_reader_t r=reader(b,w.offset); mulib_capnproto_segment_t out[2]; size_t count,word;
    assert(mulib_capnproto_message_read(&r,out,2,&count)&&count==1);
    mulib_capnproto_struct_t st; mulib_capnproto_list_t list; mulib_schemawire_span_t text;
    assert(mulib_capnproto_struct_read(out[0],0,&st)&&mulib_capnproto_struct_uint(&st,0,4,&ptr)&&ptr==42
        &&mulib_capnproto_struct_pointer(&st,0,&word)&&word==2&&mulib_capnproto_list_read(out[0],word,&list)
        &&mulib_capnproto_list_text(&list,1,&text)&&text.length==2&&!memcmp(text.data,"ab",2));
    raw[0]=2; assert(!mulib_capnproto_struct_read(seg,0,&st)); /* far pointer */
}
static void protobuf_flatbuffers(void)
{
    const unsigned char fields[]={8,42,0x13,8,1,0x14,0x1a,2,2,3};
    mulib_schemawire_reader_t r=reader(fields,sizeof(fields)); size_t budget=8;
    mulib_protobuf_item_t item;
    assert(mulib_protobuf_next(&r,8,&budget,&item)==1&&item.field.value==42);
    assert(mulib_protobuf_next(&r,8,&budget,&item)==1&&item.field.wire==3&&item.field.length==2&&item.encoded.length==4);
    mulib_buffer_t b={NULL,0,0}; assert(mulib_protobuf_write_group(&b,2,item.field.data,item.field.length,8));
    assert(b.length==4&&!memcmp(b.data,fields+2,4)); mulib_buffer_free(&b);
    assert(mulib_protobuf_next(&r,8,&budget,&item)==1&&item.field.wire==2);
    r=reader(item.field.data,item.field.length); uint64_t v;
    assert(mulib_protobuf_packed_next(&r,0,&v)==1&&v==2&&mulib_protobuf_packed_next(&r,0,&v)==1&&v==3);
    const unsigned char bad[]={0x0b,0x14}; r=reader(bad,sizeof(bad)); size_t old=budget;
    assert(mulib_protobuf_next(&r,8,&budget,&item)==-1&&r.offset==0&&budget==old);

    unsigned char fbuf[128]; size_t written;
    const unsigned char id[]={'T','E','S','T'};
    mulib_flatbuffers_scalar_field_t scalar[]={{0,4,42},{2,8,UINT64_C(0x1234567890abcdef)}};
    assert(mulib_flatbuffers_build_scalars(fbuf,sizeof(fbuf),id,scalar,2,&written));
    mulib_flatbuffers_table_t table;
    assert(mulib_flatbuffers_root_ex(fbuf,written,0,id,&table)
        &&mulib_flatbuffers_uint(&table,0,4,&v)&&v==42&&!mulib_flatbuffers_uint(&table,1,4,&v)
        &&mulib_flatbuffers_uint(&table,2,8,&v)&&v==UINT64_C(0x1234567890abcdef));
    unsigned char saved[128]; memcpy(saved,fbuf,sizeof(saved)); size_t before=written;
    assert(!mulib_flatbuffers_build_scalars(fbuf,written-1,id,scalar,2,&written)
        &&written==before&&!memcmp(saved,fbuf,sizeof(saved)));
}
/* Lightweight malformed-byte probe across every parser. Deterministic
 * pseudorandom input and bounded stack/recursion. */
static void malformed(void)
{
    uint32_t state=42; unsigned char b[64];
    for(unsigned iter=0;iter<20000;iter++) {
        size_t n=iter%sizeof(b);
        for(size_t i=0;i<n;i++) { state=state*1664525u+1013904223u; b[i]=(unsigned char)(state>>24); }
        mulib_schemawire_reader_t r=reader(b,n); mulib_schemawire_span_t s; int64_t x; size_t budget=32;
        mulib_avro_read_long(&r,&x); r=reader(b,n); mulib_avro_read_bytes(&r,1,&s);
        mulib_avro_block_t ab; r=reader(b,n); mulib_avro_read_block(&r,100,&ab);
        mulib_thrift_message_t msg; r=reader(b,n); mulib_thrift_binary_message_read(&r,&msg);
        r=reader(b,n); mulib_thrift_binary_skip(&r,MULIB_THRIFT_STRUCT,8,&budget);
        r=reader(b,n); mulib_thrift_compact_message_read(&r,&msg);
        mulib_ber_value_t ber; r=reader(b,n); budget=32; mulib_ber_read(&r,(int)(iter%3),8,&budget,&ber);
        r=reader(b,n); mulib_asn1_oer_integer_read(&r,&x);
        mulib_asn1_per_reader_t pr={b,n*8,0}; uint16_t plen; mulib_asn1_per_length_read(&pr,&plen);
        mulib_asn1_xer_integer_read("x",b,n,&x);
        mulib_cdr_reader_t cr; if(mulib_cdr_open(b,n,&cr)) mulib_cdr_bytes_read(&cr,1,&s);
        mulib_sbe_header_t sb; r=reader(b,n); mulib_sbe_header_read(&r,0,&sb);
        mulib_bond_field_t bf; r=reader(b,n); mulib_bond_field_read(&r,&bf);
        r=reader(b,n); mulib_bond_string_read(&r,1,&s);
        mulib_etch_scalar_t es; r=reader(b,n); mulib_etch_scalar_read(&r,&es);
        r=reader(b,n); mulib_etch_frame_read(&r,100,&s);
        mulib_capnproto_segment_t cs[4]; size_t c;
        r=reader(b,n); if(mulib_capnproto_message_read(&r,cs,4,&c)) {
            mulib_capnproto_struct_t st; mulib_capnproto_struct_read(cs[0],0,&st);
            mulib_capnproto_list_t l; mulib_capnproto_list_read(cs[0],0,&l);
        }
        mulib_capnproto_segment_t raw={b,n/8}; mulib_capnproto_struct_t st;
        mulib_capnproto_struct_read(raw,0,&st);
        mulib_capnproto_list_t l; mulib_capnproto_list_read(raw,0,&l);
        mulib_protobuf_item_t pi; r=reader(b,n); budget=32; mulib_protobuf_next(&r,8,&budget,&pi);
        mulib_flatbuffers_table_t ft; mulib_flatbuffers_root(b,n,&ft);
    }
}
int main(void)
{
    avro(); thrift(); asn1(); cdr_sbe(); bond_etch(); capnp(); protobuf_flatbuffers(); malformed();
    puts("Schema-directed wire fixture tests and 20000 malformed probes passed.");
    return 0;
}
