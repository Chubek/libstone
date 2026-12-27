#define MULIB_IMPL_ARENA
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_JSON
#define MULIB_IMPL_RECORD_IDL
#define MULIB_IMPL_CDDL
#define MULIB_IMPL_AVRO_SCHEMA
#include "mulib-proto3-schema.h"
#include "mulib-thrift-idl.h"
#include "mulib-asn1-schema.h"
#include "mulib-wit-schema.h"
#include "mulib-cddl.h"
#include "mulib-avro-schema.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static mulib_record_schema_t a,b,saved;
static void check(mulib_record_idl_dialect_t d,const char*s,int ok,mulib_record_schema_t*out){
 mulib_record_idl_error_t e;
 saved=*out;
 int rc=mulib_record_idl_parse(d,s,strlen(s),out,&e);
 if(rc!=ok)fprintf(stderr,"dialect %d expected %d got %d: %s (%s)\n",d,ok,rc,s,e.message?e.message:"none");
 assert(rc==ok);
 if(!ok)assert(!memcmp(out,&saved,sizeof(saved)));
}
static void avro(const char*s,int ok,mulib_record_schema_t*out){
 saved=*out;assert(mulib_avro_schema_parse(s,strlen(s),out,NULL)==ok);
 if(!ok)assert(!memcmp(out,&saved,sizeof(saved)));
}
static void cddl(const char*s,int expected){
 mulib_json_t*v=mulib_json_parse(s,strlen(s),NULL);assert(v);
 assert(mulib_cddl_validate_json(&a,v)==expected);mulib_json_destroy(v);
}
int main(void){
 check(MULIB_RECORD_PROTO3,"syntax = \"proto3\"; package test.foo; message X { int32 x = 1; optional string y = 2; repeated fixed64 z=3; reserved 4 to 7, 9; reserved \"gone\"; }",1,&a);
 assert(a.field_count==3&&a.reserved_count==3&&a.fields[2].flags==MULIB_RECORD_REPEATED);
 assert(!strcmp(a.scope,"test.foo"));
 check(MULIB_RECORD_PROTO3,"syntax=\"proto3\"; package test.foo; message X { int32 x = 1; optional string y = 2; repeated fixed64 z=3; string new_field=10; }",1,&b);
 assert(mulib_record_schema_compatible(&a,&b,0,NULL)==MULIB_RECORD_COMPATIBLE);
 check(MULIB_RECORD_PROTO3,"syntax=\"proto3\"; package test.foo; message X { int32 x = 1; optional string y = 2; repeated fixed64 z=3; string new_field=4; }",1,&b);
 assert(mulib_record_schema_compatible(&a,&b,0,NULL)==MULIB_RECORD_REUSED_NUMBER);
 check(MULIB_RECORD_PROTO3,"syntax=\"proto3\"; package test.foo; message X { int32 x = 1; optional string y = 2; reserved 3; }",1,&b);
 assert(mulib_record_schema_compatible(&a,&b,3,NULL)==MULIB_RECORD_COMPATIBLE);
 check(MULIB_RECORD_PROTO3,"syntax=\"proto3\"; package test.foo; message X { int32 x = 1; optional string y = 2; }",1,&b);
 assert(mulib_record_schema_compatible(&a,&b,3,NULL)==MULIB_RECORD_REMOVED_FIELD);
 check(MULIB_RECORD_PROTO3,"syntax=\"proto3\"; message X { int32 x=1; int32 y=1; }",0,&a);
 check(MULIB_RECORD_PROTO3,"syntax=\"proto3\"; message X { int32 x=19000; }",0,&a);
 check(MULIB_RECORD_PROTO3,"syntax=\"proto3\"; message X { int32 x=1; reserved 1 to 5; }",0,&a);
 check(MULIB_RECORD_PROTO3,"syntax=\"proto3\"; message X { int32 x=1; reserved \"x\"; }",0,&a);
 check(MULIB_RECORD_PROTO3,"syntax=\"proto3\"; message X { Foo x=1; }",0,&a);
 check(MULIB_RECORD_PROTO3,"syntax=\"proto3\"; message X { int32 x=536870912; }",0,&a);
 check(MULIB_RECORD_PROTO3,"syntax=\"proto3\"; message X { int32 x=1 [packed=false]; }",0,&a);
 check(MULIB_RECORD_PROTO3,"syntax=\"proto3\"; message X {} /*",0,&a);
 check(MULIB_RECORD_THRIFT,"struct Event { 1: required i32 id; 2: optional list<string> names }",1,&a);
 assert(a.fields[1].number==2&&a.fields[1].flags==(MULIB_RECORD_OPTIONAL|MULIB_RECORD_REPEATED));
 check(MULIB_RECORD_THRIFT,"struct Event { 1: required i32 id; 2: optional list<string> names, 3: required string extra }",1,&b);
 assert(mulib_record_schema_compatible(&a,&b,0,NULL)==MULIB_RECORD_REQUIRED_ADDITION);
 check(MULIB_RECORD_THRIFT,"struct Event { 0: required i32 id }",0,&a);
 check(MULIB_RECORD_THRIFT,"struct Event { 1: i32 id }",0,&a);
 check(MULIB_RECORD_ASN1,"Example DEFINITIONS ::= BEGIN Person ::= SEQUENCE { age INTEGER, name UTF8String OPTIONAL, payload OCTET STRING } END",1,&a);
 assert(!strcmp(a.fields[2].type,"OCTET STRING"));
 check(MULIB_RECORD_ASN1,"Example DEFINITIONS ::= BEGIN Person ::= SEQUENCE { name UTF8String OPTIONAL, age INTEGER, payload OCTET STRING } END",1,&b);
 assert(mulib_record_schema_compatible(&a,&b,0,NULL)==MULIB_RECORD_ORDER_CHANGED);
 check(MULIB_RECORD_ASN1,"Example DEFINITIONS ::= BEGIN Person ::= SEQUENCE { age INTEGER (0..5) } END",0,&a);
 check(MULIB_RECORD_ASN1,"Example DEFINITIONS ::= BEGIN Person ::= SEQUENCE { age INTEGER OPTIONAL, height INTEGER } END",0,&a);
 check(MULIB_RECORD_WIT,"record string { value: u32 }",0,&a);
 check(MULIB_RECORD_WIT,"record %string { %option: u32 }",1,&a);
 check(MULIB_RECORD_WIT,"record thing { value: %string }",0,&a);
 check(MULIB_RECORD_WIT,"record thing { value: u32, parts: option<list<string>>, }",1,&a);
 assert(a.fields[1].flags==(MULIB_RECORD_REQUIRED|MULIB_RECORD_NULLABLE|MULIB_RECORD_REPEATED));
 check(MULIB_RECORD_WIT,"record thing { value: u32, parts: list<option<string>>, }",0,&a);
 check(MULIB_RECORD_CDDL,"thing = { x: uint, ? name: tstr, nothing: nil }",1,&a);
 cddl("{\"x\":42,\"nothing\":null}",1);
 cddl("{\"x\":-1,\"nothing\":null}",0);
 cddl("{\"x\":1,\"nothing\":null,\"extra\":2}",0);
 cddl("{\"x\":1,\"name\":false,\"nothing\":null}",0);
 cddl("{\"x\":9007199254740992,\"nothing\":null}",-1);
 check(MULIB_RECORD_CDDL,"thing = { payload: bstr }",1,&a);
 cddl("{}",-1);
 check(MULIB_RECORD_CDDL,"thing = { payload: tstr / int }",0,&a);
 avro("{\"type\":\"record\",\"name\":\"com.acme.X\",\"fields\":[{\"name\":\"x\",\"type\":\"int\"}]}",1,&a);
 assert(!strcmp(a.name,"X")&&!strcmp(a.scope,"com.acme"));
 avro("{\"type\":\"record\",\"name\":\"X\",\"namespace\":\"com.acme\",\"fields\":[{\"name\":\"x\",\"type\":\"long\"},{\"name\":\"new\",\"type\":[\"null\",\"string\"],\"default\":null}]}",1,&b);
 assert(mulib_avro_schema_resolve(&a,&b,NULL)==MULIB_RECORD_COMPATIBLE);
 assert(!strcmp(b.fields[1].default_value,"null"));
 avro("{\"type\":\"record\",\"name\":\"com.acme.X\",\"fields\":[{\"name\":\"x\",\"type\":\"int\"},{\"name\":\"new\",\"type\":\"string\"}]}",1,&b);
 assert(mulib_avro_schema_resolve(&a,&b,NULL)==MULIB_RECORD_REQUIRED_ADDITION);
 avro("{\"type\":\"record\",\"name\":\"X\",\"fields\":[{\"name\":\"x\",\"type\":\"int\",\"default\":2147483648}]}",0,&a);
 avro("{\"type\":\"record\",\"name\":\"X\",\"fields\":[{\"name\":\"x\",\"type\":\"long\",\"default\":9007199254740993}]}",0,&a);
 avro("{\"type\":\"record\",\"name\":\"X\",\"fields\":[{\"name\":\"x\",\"type\":{\"type\":\"long\",\"logicalType\":\"timestamp-millis\"}}]}",0,&a);
 avro("{\"type\":\"record\",\"name\":\"X\",\"fields\":[{\"name\":\"x\",\"type\":{\"type\":\"array\",\"items\":\"double\"},\"default\":[1.25,3]}]}",1,&a);
 avro("{\"type\":\"record\",\"name\":\"X\",\"fields\":[{\"name\":\"x\",\"type\":{\"type\":\"array\",\"items\":\"double\"},\"default\":[false]}]}",0,&a);
 puts("Proto3, ASN.1, Thrift, WIT, CDDL and Avro records: passed");
}
