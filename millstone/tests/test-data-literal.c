#define MULIB_IMPL_AST
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_JSON
#define MULIB_IMPL_DATA_LITERAL
#define MULIB_IMPL_JSONC
#define MULIB_IMPL_JSON5
#define MULIB_IMPL_EDN
#define MULIB_IMPL_RON
#define MULIB_IMPL_HOCON
#define MULIB_IMPL_CUE
#define MULIB_IMPL_NIX
#define MULIB_IMPL_ION_TEXT
#include "mulib-jsonc.h"
#include "mulib-json5.h"
#include "mulib-edn.h"
#include "mulib-ron.h"
#include "mulib-hocon.h"
#include "mulib-cue.h"
#include "mulib-nix.h"
#include "mulib-ion-text.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void roundtrip(mulib_data_literal_format f,const char *src,const char *expected) {
    mulib_json_error_t err;
    mulib_json_t *v=mulib_data_literal_parse(f,src,strlen(src),&err),*w;
    char *a,*b,*out;
    if(!v)fprintf(stderr,"parse %d: %s at %zu: %s\n",(int)f,err.message,err.offset,src);
    assert(v);
    a=mulib_json_stringify(v,0); assert(a&&strcmp(a,expected)==0);
    out=mulib_data_literal_write(f,v); assert(out);
    w=mulib_data_literal_parse(f,out,strlen(out),&err);
    if(!w)fprintf(stderr,"round-trip %d: %s at %zu: %s\n",(int)f,err.message,err.offset,out);
    assert(w);
    b=mulib_json_stringify(w,0); assert(b&&strcmp(a,b)==0);
    free(a);free(b);free(out);mulib_json_destroy(w);mulib_json_destroy(v);
}
static void invalid(mulib_data_literal_format f,const char *s) {
    mulib_json_error_t err;
    mulib_json_t *v=mulib_data_literal_parse(f,s,strlen(s),&err);
    if(v)fprintf(stderr,"unexpected acceptance %d: %s\n",(int)f,s);
    assert(!v&&err.message&&err.offset<=strlen(s));
}
/* Deterministic malformed-byte smoke fuzz; successes must be safely writable. */
static void fuzz(void) {
    unsigned seed=1234567u; char data[80]; size_t i,n,j; int f;
    for(i=0;i<512;++i){
        seed=seed*1664525u+1013904223u;n=(size_t)(seed%sizeof data);
        for(j=0;j<n;++j){seed=seed*1664525u+1013904223u;data[j]=(char)(seed>>24);}
        for(f=MULIB_LITERAL_JSONC;f<=MULIB_LITERAL_ION;++f){mulib_json_t *v=mulib_data_literal_parse((mulib_data_literal_format)f,data,n,NULL);if(v){char *out=mulib_data_literal_write((mulib_data_literal_format)f,v);free(out);mulib_json_destroy(v);}}
    }
}
int main(void) {
    roundtrip(MULIB_LITERAL_JSONC,"{/*comment*/\"x\": 42}","{\"x\":42}");
    roundtrip(MULIB_LITERAL_JSON5,"{x:0x2a, s:'a\\x62\\v', n:+.5, q:1.,}","{\"x\":42,\"s\":\"ab\\u000b\",\"n\":0.5,\"q\":1}");
    roundtrip(MULIB_LITERAL_EDN,"{\"x\" [42, true nil]}","{\"x\":[42,true,null]}");
    roundtrip(MULIB_LITERAL_RON,"(x: [42, true, None])","{\"x\":[42,true,null]}");
    roundtrip(MULIB_LITERAL_HOCON,"x = 42\ny: true # ok\n","{\"x\":42,\"y\":true}");
    roundtrip(MULIB_LITERAL_CUE,"x: 42\ny: [true, null]","{\"x\":42,\"y\":[true,null]}");
    roundtrip(MULIB_LITERAL_NIX,"{ x = [42 true null]; s = \"literal \\${not}\"; }","{\"x\":[42,true,null],\"s\":\"literal ${not}\"}");
    roundtrip(MULIB_LITERAL_ION,"{x:42,y:null}","{\"x\":42,\"y\":null}");
    invalid(MULIB_LITERAL_JSONC,"[1,]");invalid(MULIB_LITERAL_JSON5,"{x: Infinity}");
    invalid(MULIB_LITERAL_JSON5,"{x: .}");invalid(MULIB_LITERAL_JSON5,"{x: -0x20000000000000}");
    invalid(MULIB_LITERAL_JSON5,"{x: 42,x:43}");invalid(MULIB_LITERAL_EDN,"{:x 1}");
    invalid(MULIB_LITERAL_RON,"Some(1)"); invalid(MULIB_LITERAL_HOCON,"x = ${other}");
    invalid(MULIB_LITERAL_CUE,"x: int & >0");invalid(MULIB_LITERAL_NIX,"{x = \"${x}\";}");
    invalid(MULIB_LITERAL_ION,"a::42");invalid(MULIB_LITERAL_JSON5,"/* unfinished");
    invalid(MULIB_LITERAL_JSON5,"[true false]");invalid(MULIB_LITERAL_JSON5,"[01]");
    invalid(MULIB_LITERAL_JSON5,"['\\uD800']");invalid(MULIB_LITERAL_NIX,"{x=1}");
    fuzz();
    puts("data-literal profiles passed");return 0;
}
