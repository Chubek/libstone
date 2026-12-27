#define MULIB_IMPL_RECORD_IDL
#include "mulib-record-idl.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void){
 static mulib_record_schema_t s,b;
 const char*cases[]={"syntax=\"proto3\"; message X { int32 x=1; reserved 2,3 to max; }",
 "struct X { 1: required i32 x, 2: optional list<string> names }",
 "Mod DEFINITIONS ::= BEGIN X ::= SEQUENCE { a INTEGER, b UTF8String OPTIONAL } END",
 "record x { a: option<list<string>>, b: u32 }",
 "x = { a: tstr, ? b: uint }"};
 unsigned state=12345;
 for(unsigned i=0;i<5000;i++){
   unsigned dialect=i%5;char p[256];size_t n=strlen(cases[dialect]);memcpy(p,cases[dialect],n);
   state=state*1664525u+1013904223u;p[state%n]=(char)(state>>24);
   state=state*1664525u+1013904223u;p[state%n]=(char)(state>>24);
   b=s;
   int ok=mulib_record_idl_parse((mulib_record_idl_dialect_t)(dialect+1),p,n,&s,NULL);
   if(ok)assert(mulib_record_schema_check(&s));else assert(!memcmp(&s,&b,sizeof(s)));
 }puts("5000 mutated IDL parser calls");
}
