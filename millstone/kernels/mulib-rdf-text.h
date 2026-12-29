/** @file mulib-rdf-text.h N-Triples, N-Quads and line-oriented Turtle profile.
 * Supports Unicode RDF names, including Turtle prefixed names with local
 * escapes, and short single- or double-quoted Turtle literals.
 */
#ifndef MULIB_RDF_TEXT_H
#define MULIB_RDF_TEXT_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum mulib_rdf_text_format { MULIB_RDF_NTRIPLES, MULIB_RDF_NQUADS, MULIB_RDF_TURTLE } mulib_rdf_text_format;
typedef enum mulib_rdf_term_kind { MULIB_RDF_IRI, MULIB_RDF_BNODE, MULIB_RDF_LITERAL, MULIB_RDF_PREFIXED } mulib_rdf_term_kind;
/* Lexical terms are borrowed, including delimiters, escape spelling, and
 * literal suffix. Source must remain alive; no implicit URI resolution. */
typedef struct mulib_rdf_term { const char *text; size_t length; mulib_rdf_term_kind kind; } mulib_rdf_term;
typedef struct mulib_rdf_statement { mulib_rdf_term subject,predicate,object,graph; int has_graph; } mulib_rdf_statement;
typedef int (*mulib_rdf_statement_fn)(void *,const mulib_rdf_statement *);
typedef int (*mulib_rdf_prefix_fn)(void *,const char *prefix,size_t length,const mulib_rdf_term *iri);
int mulib_rdf_text_parse(mulib_rdf_text_format format,const char *text,size_t length,mulib_rdf_statement_fn statement,mulib_rdf_prefix_fn prefix,void *user,size_t *error_offset);
/* Serialize an N-Triples/N-Quads statement or an unprefixed Turtle triple.
 * Revalidates lexical tokens and returns malloc-owned NUL-terminated text. */
char *mulib_rdf_text_write(mulib_rdf_text_format format,const mulib_rdf_statement *statement);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RDF_TEXT) && !defined(MULIB_RDF_TEXT_IMPLEMENTED)
#define MULIB_RDF_TEXT_IMPLEMENTED
#include "mulib-utf8.h"
#include "mulib-strbuf.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_rdf_scan_ {const char *s;size_t p,n;mulib_rdf_text_format f;} mulib_rdf_scan_;
static int mulib_rdf_peek_(const mulib_rdf_scan_ *a){return a->p<a->n?(unsigned char)a->s[a->p]:-1;}
static int mulib_rdf_get_(mulib_rdf_scan_ *a,int c){if(mulib_rdf_peek_(a)!=c)return 0;++a->p;return 1;}
static int mulib_rdf_space_(mulib_rdf_scan_ *a){size_t p=a->p;while(mulib_rdf_peek_(a)==' '||mulib_rdf_peek_(a)=='\t')++a->p;return p!=a->p;}
static int mulib_rdf_alpha_(uint32_t c){return(c>='A'&&c<='Z')||(c>='a'&&c<='z');}
static int mulib_rdf_digit_(uint32_t c){return c>='0'&&c<='9';}
static int mulib_rdf_hex_(int c){
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
static int mulib_rdf_uchar_(mulib_rdf_scan_ *a,int c,uint32_t *value){
    int i,k;uint32_t x=0;int len=c=='u'?4:c=='U'?8:0;
    if(!len)return 0;
    for(i=0;i<len;++i){k=mulib_rdf_hex_(mulib_rdf_peek_(a));if(k<0)return 0;++a->p;x=x*16u+(uint32_t)k;}
    if(value)*value=x;
    return x<=0x10ffffu&&!(x>=0xd800u&&x<=0xdfffu);
}
static int mulib_rdf_iri_(mulib_rdf_scan_ *a) {
    int c,absolute=0,scheme=1,first=1;
    if(!mulib_rdf_get_(a,'<'))return 0;
    while((c=mulib_rdf_peek_(a))>=0&&c!='>'){
        uint32_t decoded=(uint32_t)c;
        ++a->p;
        if(c=='\\'){c=mulib_rdf_peek_(a);if(c<0)return 0;++a->p;if(!mulib_rdf_uchar_(a,c,&decoded))return 0;}
        else if(c<=32||c=='<'||c=='"'||c=='{'||c=='}'||c=='|'||c=='^'||c=='`')return 0;
        if(scheme&&!absolute){
            if(!first&&decoded==':')absolute=1;
            else if(!mulib_rdf_alpha_(decoded)&&(first||
                    !(mulib_rdf_digit_(decoded)||decoded=='+'||decoded=='-'||decoded=='.')))scheme=0;
        }
        first=0;
    }
    /* Relative URI references allowed for Turtle only. No base resolution. */
    return mulib_rdf_get_(a,'>')&&(a->f==MULIB_RDF_TURTLE||absolute);
}
/* PN_CHARS_BASE and PN_CHARS from the RDF 1.1 Turtle grammar. */
static int mulib_rdf_pn_base_(uint32_t c){
    return mulib_rdf_alpha_(c)||(c>=0xc0&&c<=0xd6)||(c>=0xd8&&c<=0xf6)||
           (c>=0xf8&&c<=0x2ff)||(c>=0x370&&c<=0x37d)||(c>=0x37f&&c<=0x1fff)||
           (c>=0x200c&&c<=0x200d)||(c>=0x2070&&c<=0x218f)||(c>=0x2c00&&c<=0x2fef)||
           (c>=0x3001&&c<=0xd7ff)||(c>=0xf900&&c<=0xfdcf)||(c>=0xfdf0&&c<=0xfffd)||
           (c>=0x10000&&c<=0xeffff);
}
static int mulib_rdf_pn_start_(uint32_t c){
    return mulib_rdf_pn_base_(c)||c=='_'||mulib_rdf_digit_(c);
}
static int mulib_rdf_pn_char_(uint32_t c){
    return mulib_rdf_pn_start_(c)||c=='-'||c==0xb7||
           (c>=0x300&&c<=0x36f)||(c>=0x203f&&c<=0x2040);
}
static size_t mulib_rdf_codepoint_(const mulib_rdf_scan_ *a,uint32_t *c){
    size_t width;
    return mulib_utf8_decode((const unsigned char *)a->s+a->p,a->n-a->p,c,&width)?width:0;
}
static size_t mulib_rdf_local_escape_(const mulib_rdf_scan_ *a){
    int c=mulib_rdf_peek_(a);
    if(c=='%'&&a->n-a->p>=3&&mulib_rdf_hex_((unsigned char)a->s[a->p+1])>=0&&
       mulib_rdf_hex_((unsigned char)a->s[a->p+2])>=0)return 3;
    if(c=='\\'&&a->n-a->p>=2&&a->s[a->p+1]&&
       strchr("_~.-!$&'()*+,;=/?#@%",a->s[a->p+1]))return 2;
    return 0;
}
static void mulib_rdf_name_tail_(mulib_rdf_scan_ *a,int local){
    size_t end=a->p,width;
    uint32_t c;
    while((width=mulib_rdf_codepoint_(a,&c))!=0){
        if(c=='.'){a->p+=width;continue;}
        if(!mulib_rdf_pn_char_(c)&&!(local&&c==':')){
            if(!local||!(width=mulib_rdf_local_escape_(a)))break;
        }
        a->p+=width;end=a->p;
    }
    /* A final unescaped dot belongs to the statement, not the name. */
    a->p=end;
}
static int mulib_rdf_namespace_(mulib_rdf_scan_ *a){
    uint32_t c;size_t width=mulib_rdf_codepoint_(a,&c);
    if(width&&mulib_rdf_pn_base_(c)){a->p+=width;mulib_rdf_name_tail_(a,0);}
    return mulib_rdf_get_(a,':');
}
static int mulib_rdf_pref_(mulib_rdf_scan_ *a){
    uint32_t c;size_t width;
    if(!mulib_rdf_namespace_(a))return 0;
    width=mulib_rdf_codepoint_(a,&c);
    if(!width||(!mulib_rdf_pn_start_(c)&&c!=':'))width=mulib_rdf_local_escape_(a);
    if(width){a->p+=width;mulib_rdf_name_tail_(a,1);}
    return 1;
}
static int mulib_rdf_term_(mulib_rdf_scan_ *a,mulib_rdf_term *t,int role){
    size_t s=a->p;int c=mulib_rdf_peek_(a);
    if(c=='<'){if(!mulib_rdf_iri_(a))return 0;t->kind=MULIB_RDF_IRI;}
    else if(c=='_'&&role!=1){
        uint32_t label;size_t width;
        ++a->p;
        if(!mulib_rdf_get_(a,':'))return 0;
        width=mulib_rdf_codepoint_(a,&label);
        if(!width||!mulib_rdf_pn_start_(label))return 0;
        a->p+=width;mulib_rdf_name_tail_(a,0);
        t->kind=MULIB_RDF_BNODE;
    }else if(role==2&&(c=='"'||(c=='\''&&a->f==MULIB_RDF_TURTLE))){
        int quote=c;
        ++a->p;
        while((c=mulib_rdf_peek_(a))>=0&&c!=quote){
            ++a->p;
            if(c=='\\'){
                c=mulib_rdf_peek_(a);if(c<0)return 0;++a->p;
                if(c=='u'||c=='U'){if(!mulib_rdf_uchar_(a,c,NULL))return 0;}
                else if(c!='t'&&c!='b'&&c!='n'&&c!='r'&&c!='f'&&c!='"'&&c!='\''&&c!='\\')return 0;
            }
        }
        if(!mulib_rdf_get_(a,quote))return 0;
        if(mulib_rdf_get_(a,'@')){
            if(!mulib_rdf_alpha_(mulib_rdf_peek_(a)))return 0;
            while(mulib_rdf_alpha_(mulib_rdf_peek_(a)))++a->p;
            while(mulib_rdf_get_(a,'-')){
                if(!mulib_rdf_alpha_(mulib_rdf_peek_(a))&&!mulib_rdf_digit_(mulib_rdf_peek_(a)))return 0;
                while(mulib_rdf_alpha_(mulib_rdf_peek_(a))||mulib_rdf_digit_(mulib_rdf_peek_(a)))++a->p;
            }
        }else if(mulib_rdf_get_(a,'^')){
            if(!mulib_rdf_get_(a,'^'))return 0;
            if(mulib_rdf_peek_(a)=='<'){if(!mulib_rdf_iri_(a))return 0;}
            else if(a->f!=MULIB_RDF_TURTLE||!mulib_rdf_pref_(a))return 0;
        }
        t->kind=MULIB_RDF_LITERAL;
    }else if(a->f==MULIB_RDF_TURTLE){
        if(!mulib_rdf_pref_(a)){
            if(role!=1||c!='a')return 0;
            a->p=s+1;
        }
        t->kind=MULIB_RDF_PREFIXED;
    }else return 0;
    t->text=a->s+s;t->length=a->p-s;return 1;
}
int mulib_rdf_text_parse(mulib_rdf_text_format f,const char *s,size_t n,mulib_rdf_statement_fn cb,mulib_rdf_prefix_fn prefix,void *u,size_t *err){
    size_t p=0;mulib_rdf_scan_ a={s,0,0,f};
    if(err)*err=0;
    if(!s||!cb||f<MULIB_RDF_NTRIPLES||f>MULIB_RDF_TURTLE||n>16u*1024u*1024u||!mulib_utf8_validate((const unsigned char *)s,n))return 0;
    while(p<n){
        mulib_rdf_statement st;mulib_rdf_term iri;size_t pref,len;int is_prefix=0;
        memset(&st,0,sizeof st);a.p=p;while(p<n&&s[p]!='\n'&&s[p]!='\r')++p;a.n=p;
        if(p<n&&s[p]=='\r')++p;
        if(p<n&&s[p]=='\n')++p;
        mulib_rdf_space_(&a);
        if(a.p==a.n||mulib_rdf_peek_(&a)=='#')continue;
        if(f==MULIB_RDF_TURTLE&&a.n-a.p>=7&&!memcmp(s+a.p,"@prefix",7)) {
            is_prefix=1;a.p+=7;if(!mulib_rdf_space_(&a))goto fail;
            pref=a.p;if(!mulib_rdf_namespace_(&a))goto fail;
            len=a.p-pref-1;
            mulib_rdf_space_(&a);
            iri.text=s+a.p;if(!mulib_rdf_iri_(&a))goto fail;iri.length=(size_t)(s+a.p-iri.text);iri.kind=MULIB_RDF_IRI;
        }else{
            if(!mulib_rdf_term_(&a,&st.subject,0))goto fail;
            mulib_rdf_space_(&a);
            if(!mulib_rdf_term_(&a,&st.predicate,1))goto fail;
            mulib_rdf_space_(&a);
            if(!mulib_rdf_term_(&a,&st.object,2))goto fail;
            mulib_rdf_space_(&a);
            if(f==MULIB_RDF_NQUADS&&mulib_rdf_peek_(&a)!='.'){
                if(!mulib_rdf_term_(&a,&st.graph,3))goto fail;
                st.has_graph=1;
            }
        }
        mulib_rdf_space_(&a);if(!mulib_rdf_get_(&a,'.'))goto fail;
        mulib_rdf_space_(&a);if(a.p<a.n&&mulib_rdf_peek_(&a)!='#')goto fail;
        if(is_prefix){if(!prefix||!prefix(u,s+pref,len,&iri))goto fail;}
        else if(!cb(u,&st))goto fail;
    }
    return 1;
fail:if(err)*err=a.p;return 0;
}
static int mulib_rdf_count_(void *u,const mulib_rdf_statement *st){size_t *n=(size_t *)u;(void)st;++*n;return 1;}
char *mulib_rdf_text_write(mulib_rdf_text_format f,const mulib_rdf_statement *st){
    mulib_strbuf_t b;const mulib_rdf_term *ts[4];size_t i,n=0;mulib_rdf_scan_ scan;
    if(!st||(st->has_graph&&f!=MULIB_RDF_NQUADS))return NULL;
    ts[0]=&st->subject;ts[1]=&st->predicate;ts[2]=&st->object;ts[3]=&st->graph;
    mulib_strbuf_init(&b);
    for(i=0;i<(st->has_graph?4u:3u);++i){
        mulib_rdf_term parsed;
        if(!ts[i]->text||ts[i]->length>16u*1024u*1024u)goto fail;
        scan.s=ts[i]->text;scan.p=0;scan.n=ts[i]->length;scan.f=f;
        if(!mulib_rdf_term_(&scan,&parsed,(int)i)||scan.p!=scan.n||parsed.kind!=ts[i]->kind||parsed.kind==MULIB_RDF_PREFIXED)goto fail;
        if(i&&!mulib_strbuf_putc(&b,' '))goto fail;
        if(!mulib_strbuf_append_n(&b,ts[i]->text,ts[i]->length))goto fail;
    }
    if(!mulib_strbuf_append(&b," .\n")||!mulib_rdf_text_parse(f,b.data,b.length,mulib_rdf_count_,NULL,&n,NULL)||n!=1)goto fail;
    return b.data;
fail:mulib_strbuf_free(&b);return NULL;
}
#ifdef __cplusplus
}
#endif
#endif
