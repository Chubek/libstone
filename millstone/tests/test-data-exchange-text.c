#define MULIB_IMPL_CSV
#define MULIB_IMPL_TSV
#define MULIB_IMPL_INI
#define MULIB_IMPL_AST
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_JSON
#define MULIB_IMPL_BASE64
#define MULIB_IMPL_LDIF
#define MULIB_IMPL_SYLK
#define MULIB_IMPL_RDF_TEXT
#define MULIB_IMPL_NTRIPLES
#define MULIB_IMPL_NQUADS
#define MULIB_IMPL_TURTLE
#define MULIB_IMPL_KDL
#define MULIB_IMPL_JSONLD
#include "mulib-csv.h"
#include "mulib-tsv.h"
#include "mulib-ini.h"
#include "mulib-ldif.h"
#include "mulib-sylk.h"
#include "mulib-ntriples.h"
#include "mulib-nquads.h"
#include "mulib-turtle.h"
#include "mulib-kdl.h"
#include "mulib-jsonld.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int csv_row(void *u,const char *const *f,size_t n){int *calls=(int *)u;assert(n==3&&!strcmp(f[0],"a")&&!strcmp(f[1],"b\"c")&&!strcmp(f[2],""));++*calls;return 1;}
static int ini_entry(void *u,const char *section,const char *key,const char *value){int *calls=(int *)u;assert(!strcmp(section,"main")&&!strcmp(key,"name")&&!strcmp(value,"value"));++*calls;return 1;}
static void test_writers(void){const char *f[]={"a", "b\"c", ""};const char *p;size_t n;mulib_tsv_t row;int calls=0;char *s=mulib_csv_write_row(f,3);assert(s&&mulib_csv_parse(s,csv_row,&calls)&&calls==1);free(s);s=mulib_tsv_write_row(f,3);assert(s&&!strcmp(s,"a\tb\"c\t"));mulib_tsv_init(&row,s,strlen(s));assert(mulib_tsv_next(&row,&p,&n)&&n==1&&*p=='a');assert(mulib_tsv_next(&row,&p,&n)&&n==3&&!memcmp(p,"b\"c",3));assert(mulib_tsv_next(&row,&p,&n)&&n==0);assert(!mulib_tsv_next(&row,&p,&n));free(s);s=mulib_ini_write_entry("main","name","value");assert(s&&mulib_ini_parse(s,ini_entry,&calls)&&calls==2);free(s);assert(!mulib_ini_write_entry("main"," name","value"));}
static int ldif(void *u,size_t record,const char *a,size_t an,const unsigned char *v,size_t n){size_t *i=(size_t *)u;assert(record==0);if(*i==0){assert(an==2&&!memcmp(a,"dn",2)&&n==4&&!memcmp(v,"cn=x",4));}else if(*i==1){assert(an==2&&!memcmp(a,"cn",2)&&n==3&&!memcmp(v,"foo",3));}else{assert(an==5&&!memcmp(a,"photo",5)&&n==3&&v[0]==0&&v[1]==1&&v[2]==255);}++*i;return 1;}
static int sylk(void *u,uint32_t y,uint32_t x,int text,const char *v,size_t n){size_t *i=(size_t *)u;assert(y==2);if(*i==0){assert(x==3&&text&&n==4&&!memcmp(v,"a;\"b",4));}else{assert(x==4&&!text&&n==2&&!memcmp(v,"42",2));}++*i;return 1;}
static int quad(void *u,const mulib_rdf_statement *s){size_t *n=(size_t *)u;char *t;assert(s->has_graph&&s->object.kind==MULIB_RDF_LITERAL);t=mulib_nquads_write(s);assert(t);free(t);++*n;return 1;}
static int triple(void *u,const mulib_rdf_statement *s){size_t *n=(size_t *)u;assert(!s->has_graph);++*n;return 1;}
static int prefix(void *u,const char *p,size_t n,const mulib_rdf_term *iri){size_t *count=(size_t *)u;assert(n==2&&!memcmp(p,"ex",2)&&iri->kind==MULIB_RDF_IRI);++*count;return 1;}
static int any_ldif(void *u,size_t r,const char *a,size_t an,const unsigned char *v,size_t n){(void)u;(void)r;(void)a;(void)an;(void)v;(void)n;return 1;}
static int any_cell(void *u,uint32_t y,uint32_t x,int t,const char *v,size_t n){(void)u;(void)y;(void)x;(void)t;(void)v;(void)n;return 1;}
static int any_rdf(void *u,const mulib_rdf_statement *st){(void)u;(void)st;return 1;}
static int any_prefix(void *u,const char *p,size_t n,const mulib_rdf_term *iri){(void)u;(void)p;(void)n;(void)iri;return 1;}
static void fuzz(void){unsigned seed=54321u;char b[80];size_t i,j,n;for(i=0;i<512;++i){
 seed=seed*1664525u+1013904223u;n=(size_t)(seed%sizeof b);
 for(j=0;j<n;++j){seed=seed*1664525u+1013904223u;b[j]=(char)(seed>>24);}
 (void)mulib_ldif_parse(b,n,any_ldif,NULL,NULL);(void)mulib_sylk_parse(b,n,any_cell,NULL,NULL);
 for(int f=MULIB_RDF_NTRIPLES;f<=MULIB_RDF_TURTLE;++f)(void)mulib_rdf_text_parse((mulib_rdf_text_format)f,b,n,any_rdf,any_prefix,NULL,NULL);
 mulib_json_destroy(mulib_kdl_parse(b,n,NULL));mulib_json_destroy(mulib_jsonld_expand(b,n,NULL));
}}
int main(void){
    const char *s="version: 1\r\ndn: cn=x\r\ncn: f\r\n oo\r\nphoto:: AAH/\r\n";size_t i=0,err=0;char *t,*a,*b;mulib_json_t *v,*w;
    assert(mulib_ldif_parse(s,strlen(s),ldif,&i,&err)&&i==3);
    t=mulib_ldif_write_field("photo","\0\1\xff",3);assert(t&&!strcmp(t,"photo:: AAH/\n"));free(t);
    s="dn: cn=x\nphoto:< https://example.com";i=0;assert(!mulib_ldif_parse(s,strlen(s),ldif,&i,&err));
    s="ID;Ptest\nC;Y2;X3;K\"a;;\"\"b\"\nC;X4;K42\nE\n";i=0;assert(mulib_sylk_parse(s,strlen(s),sylk,&i,&err)&&i==2);
    t=mulib_sylk_write_cell(2,3,1,"a;\"b",4);assert(t&&!strcmp(t,"C;Y2;X3;K\"a;;\"\"b\"\n"));free(t);
    s="ID\nC;Y1;X1;E=1+2\nE\n";assert(!mulib_sylk_parse(s,strlen(s),sylk,&i,&err));
    s="<http://ex/s> <http://ex/p> \"hi\\n\"@en-US <http://ex/g> . # comment\n";i=0;assert(mulib_nquads_parse(s,strlen(s),quad,NULL,&i,&err)&&i==1);
    s="_:x <urn:p> <urn:o> .\n";i=0;assert(mulib_ntriples_parse(s,strlen(s),triple,NULL,&i,&err)&&i==1);
    s="@prefix ex: <http://ex/> .\nex:s a ex:T .\n";i=0;assert(mulib_turtle_parse(s,strlen(s),triple,prefix,&i,&err)&&i==2);
    s="<urn:s> <urn:p> \"\\uD800\" .";assert(!mulib_ntriples_parse(s,strlen(s),triple,NULL,&i,&err));
    s="server localhost port=42 enabled=#true {\n child \"hi\" #null;\n}\n";
    v=mulib_kdl_parse(s,strlen(s),NULL);assert(v);a=mulib_json_stringify(v,0);t=mulib_kdl_write(v);assert(t);w=mulib_kdl_parse(t,strlen(t),NULL);assert(w);b=mulib_json_stringify(w,0);assert(a&&b&&!strcmp(a,b));free(a);free(b);free(t);mulib_json_destroy(v);mulib_json_destroy(w);
    s="node duplicate=1 duplicate=2";assert(!mulib_kdl_parse(s,strlen(s),NULL));
    s="{\"@context\":{\"ex\":\"https://example.com/\",\"name\":\"https://example.com/name\"},\"@id\":\"ex:s\",\"@type\":\"ex:Person\",\"name\":\"Ada\"}";
    v=mulib_jsonld_expand(s,strlen(s),NULL);assert(v);a=mulib_json_stringify(v,0);assert(a&&!strcmp(a,"[{\"@id\":\"https://example.com/s\",\"@type\":[\"https://example.com/Person\"],\"https://example.com/name\":[{\"@value\":\"Ada\"}]}]"));
    t=mulib_jsonld_write_expanded(v,0);assert(t&&!strcmp(t,a));free(t);free(a);mulib_json_destroy(v);
    s="{\"@context\":\"https://remote/context\",\"x\":1}";assert(!mulib_jsonld_expand(s,strlen(s),NULL));
    test_writers();fuzz();
    puts("text exchange profiles passed");return 0;
}
