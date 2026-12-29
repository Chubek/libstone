/** @file mulib-jsonld.h Local-context JSON-LD expansion profile, no network. */
#ifndef MULIB_JSONLD_H
#define MULIB_JSONLD_H
#include "mulib-json.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Expand explicit local term and prefix mappings, @id, @type, and property
 * scalar/reference/value arrays into an owned expanded-node array. No remote
 * contexts, arbitrary context directives, lists, reverse properties or nested
 * blank-node generation. Unsupported semantics fail explicitly. */
mulib_json_t *mulib_jsonld_expand(const char *text,size_t length,mulib_json_error_t *error);
/* Serialize expanded JSON-LD as ordinary JSON. Input is validated against the
 * supported expanded profile. Returns malloc-owned text. */
char *mulib_jsonld_write_expanded(const mulib_json_t *value,int pretty);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_JSONLD) && !defined(MULIB_JSONLD_IMPLEMENTED)
#define MULIB_JSONLD_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
static int mulib_jsonld_eq_(const char *s,size_t n,const char *t){return n==strlen(t)&&!memcmp(s,t,n);}
static int mulib_jsonld_alpha_(unsigned char c){return(c>='A'&&c<='Z')||(c>='a'&&c<='z');}
static int mulib_jsonld_digit_(unsigned char c){return c>='0'&&c<='9';}
static int mulib_jsonld_iri_chars_(const char *s,size_t n){
    size_t i;
    for(i=0;i<n;++i){
        unsigned char c=(unsigned char)s[i];
        if(c<=32||c==127||c=='<'||c=='>'||c=='"'||c=='\\'||c=='{'||c=='}'||c=='|'||c=='^'||c=='`')return 0;
    }
    return 1;
}
static int mulib_jsonld_uri_(const char *s,size_t n){
    size_t i;
    if(!s||!n||!mulib_jsonld_alpha_((unsigned char)s[0]))return 0;
    for(i=1;i<n;++i){
        unsigned char c=(unsigned char)s[i];
        if(c==':')return mulib_jsonld_iri_chars_(s+i+1,n-i-1);
        if(!mulib_jsonld_alpha_(c)&&!mulib_jsonld_digit_(c)&&c!='+'&&c!='-'&&c!='.')return 0;
    }
    return 0;
}
static char *mulib_jsonld_join_(const char *a,size_t an,const char *b,size_t bn){char *s;if(an>16u*1024u*1024u||bn>16u*1024u*1024u||an+bn>16u*1024u*1024u||!mulib_jsonld_iri_chars_(b,bn))return NULL;s=(char *)malloc(an+bn+1);if(s){memcpy(s,a,an);memcpy(s+an,b,bn);s[an+bn]=0;}return s;}
static int mulib_jsonld_context_(const mulib_json_t *ctx){size_t i,n,len;const char *k,*s;if(!ctx)return 1;if(mulib_json_typeof(ctx)!=MULIB_JSON_OBJECT)return 0;for(i=0;i<mulib_json_size(ctx);++i){k=mulib_json_key(ctx,i,&n);s=mulib_json_text(mulib_json_at(ctx,i),&len);if(!k||!n||memchr(k,0,n)||(k[0]=='@'&&!mulib_jsonld_eq_(k,n,"@vocab"))||!s||!mulib_jsonld_uri_(s,len)||memchr(s,0,len))return 0;}return 1;}
static char *mulib_jsonld_expand_iri_(const mulib_json_t *ctx,const char *s,size_t n,int vocab){
    const char *colon,*suffix,*v;size_t len,suffix_len;mulib_json_t *mapped;
    if(!s||!n||memchr(s,0,n)||s[0]=='@')return NULL;
    if(vocab&&ctx){mapped=mulib_json_get_n(ctx,s,n);v=mulib_json_text(mapped,&len);if(v)return mulib_jsonld_join_(v,len,"",0);}
    colon=(const char *)memchr(s,':',n);
    if(colon){
        suffix=colon+1;suffix_len=n-(size_t)(suffix-s);
        if(colon==s+1&&s[0]=='_')return suffix_len?mulib_jsonld_join_("_:",2,suffix,suffix_len):NULL;
        /* An existing scheme:// IRI must not be rewritten by a context prefix. */
        if(ctx&&!(suffix_len>=2&&suffix[0]=='/'&&suffix[1]=='/')){
            mapped=mulib_json_get_n(ctx,s,(size_t)(colon-s));v=mulib_json_text(mapped,&len);
            /* This profile follows simple term prefix definitions only when
             * their mapped IRI ends in a delimiter. */
            if(v&&len&&(v[len-1]=='/'||v[len-1]=='#'||v[len-1]==':'))return mulib_jsonld_join_(v,len,suffix,suffix_len);
        }
        if(mulib_jsonld_uri_(s,n))return mulib_jsonld_join_(s,n,"",0);
        return NULL;
    }
    if(vocab&&ctx){v=mulib_json_text(mulib_json_get(ctx,"@vocab"),&len);if(v)return mulib_jsonld_join_(v,len,s,n);}
    return NULL;
}
static mulib_json_t *mulib_jsonld_copy_(const mulib_json_t *v){const char *s;size_t n;switch(mulib_json_typeof(v)){case MULIB_JSON_STRING:s=mulib_json_text(v,&n);return mulib_json_string_n(s,n);case MULIB_JSON_NUMBER:return mulib_json_number(mulib_json_numeric(v));case MULIB_JSON_BOOL:return mulib_json_bool(mulib_json_boolean(v));default:return NULL;}}
static int mulib_jsonld_put_(mulib_json_t *o,const char *key,mulib_json_t *v){if(!v)return 0;if(!mulib_json_set(o,key,v)){mulib_json_destroy(v);return 0;}return 1;}
static mulib_json_t *mulib_jsonld_id_(const mulib_json_t *v,const mulib_json_t *ctx,int vocab){size_t n;const char *s=mulib_json_text(v,&n);char *x=mulib_jsonld_expand_iri_(ctx,s,s?n:0,vocab);mulib_json_t *out;if(!x)return NULL;out=mulib_json_string(x);free(x);return out;}
static int mulib_jsonld_lang_(const char *s,size_t n){
    size_t i=0;
    while(i<n&&mulib_jsonld_alpha_((unsigned char)s[i]))++i;
    if(!i)return 0;
    while(i<n){
        size_t start;
        if(s[i++]!='-')return 0;
        start=i;
        while(i<n&&(mulib_jsonld_alpha_((unsigned char)s[i])||mulib_jsonld_digit_((unsigned char)s[i])))++i;
        if(i==start)return 0;
    }
    return 1;
}
static mulib_json_t *mulib_jsonld_value_(const mulib_json_t *v,const mulib_json_t *ctx){
    mulib_json_t *o=mulib_json_new(MULIB_JSON_OBJECT),*id,*value,*lang,*type;size_t n;const char *s;
    if(!o)return NULL;
    if(mulib_json_typeof(v)==MULIB_JSON_OBJECT){
        id=mulib_json_get(v,"@id");value=mulib_json_get(v,"@value");lang=mulib_json_get(v,"@language");type=mulib_json_get(v,"@type");
        if(id&&mulib_json_size(v)==1){if(!mulib_jsonld_put_(o,"@id",mulib_jsonld_id_(id,ctx,0)))goto fail;}
        else if(value&&!(lang&&type)&&mulib_json_size(v)==1u+(lang||type)){
            if(!mulib_jsonld_put_(o,"@value",mulib_jsonld_copy_(value)))goto fail;
            if(lang){s=mulib_json_text(lang,&n);if(mulib_json_typeof(value)!=MULIB_JSON_STRING||!s||!mulib_jsonld_lang_(s,n)||!mulib_jsonld_put_(o,"@language",mulib_jsonld_copy_(lang)))goto fail;}
            if(type&&!mulib_jsonld_put_(o,"@type",mulib_jsonld_id_(type,ctx,1)))goto fail;
        }else goto fail;
    }else if(!mulib_jsonld_put_(o,"@value",mulib_jsonld_copy_(v)))goto fail;
    return o;
fail:mulib_json_destroy(o);return NULL;
}
static mulib_json_t *mulib_jsonld_values_(const mulib_json_t *v,const mulib_json_t *ctx,int types){
    int array=mulib_json_typeof(v)==MULIB_JSON_ARRAY;size_t i,n=array?mulib_json_size(v):1;mulib_json_t *out=mulib_json_new(MULIB_JSON_ARRAY),*w;
    if(!out)return NULL;
    for(i=0;i<n;++i){const mulib_json_t *x=array?mulib_json_at(v,i):v;w=types?mulib_jsonld_id_(x,ctx,1):mulib_jsonld_value_(x,ctx);if(!w||!mulib_json_append(out,w)){mulib_json_destroy(w);mulib_json_destroy(out);return NULL;}}
    return out;
}
static mulib_json_t *mulib_jsonld_node_(const mulib_json_t *v,const mulib_json_t *inherited){
    const mulib_json_t *ctx=mulib_json_get(v,"@context");mulib_json_t *o,*x,*w;size_t i,n;const char *key;char *expanded;
    if(mulib_json_typeof(v)!=MULIB_JSON_OBJECT)return NULL;
    if(ctx&&inherited)return NULL; /* no silent context override */
    if(!ctx)ctx=inherited;
    if(!mulib_jsonld_context_(ctx))return NULL;
    o=mulib_json_new(MULIB_JSON_OBJECT);if(!o)return NULL;
    for(i=0;i<mulib_json_size(v);++i){key=mulib_json_key(v,i,&n);x=mulib_json_at(v,i);if(!n||memchr(key,0,n))goto fail;
        if(mulib_jsonld_eq_(key,n,"@context"))continue;
        if(mulib_jsonld_eq_(key,n,"@id")){if(!mulib_jsonld_put_(o,"@id",mulib_jsonld_id_(x,ctx,0)))goto fail;continue;}
        if(mulib_jsonld_eq_(key,n,"@type")){if(!mulib_jsonld_put_(o,"@type",mulib_jsonld_values_(x,ctx,1)))goto fail;continue;}
        expanded=mulib_jsonld_expand_iri_(ctx,key,n,1);if(!expanded)goto fail;
        if(mulib_json_get(o,expanded)){free(expanded);goto fail;}
        w=mulib_jsonld_values_(x,ctx,0);if(!mulib_jsonld_put_(o,expanded,w)){free(expanded);goto fail;}free(expanded);
    }
    return o;
fail:mulib_json_destroy(o);return NULL;
}
static mulib_json_t *mulib_jsonld_expand_tree_(const mulib_json_t *v){
    const mulib_json_t *ctx=NULL,*g=mulib_json_get(v,"@graph"),*src=v,*node;mulib_json_t *out,*w;size_t i,n;int array;
    if(g){ctx=mulib_json_get(v,"@context");if(mulib_json_size(v)!=1u+(ctx!=NULL)||!mulib_jsonld_context_(ctx))return NULL;src=g;}
    array=mulib_json_typeof(src)==MULIB_JSON_ARRAY;n=array?mulib_json_size(src):1;out=mulib_json_new(MULIB_JSON_ARRAY);if(!out)return NULL;
    for(i=0;i<n;++i){node=array?mulib_json_at(src,i):src;w=mulib_jsonld_node_(node,ctx);if(!w||!mulib_json_append(out,w)){mulib_json_destroy(w);mulib_json_destroy(out);return NULL;}}
    return out;
}
mulib_json_t *mulib_jsonld_expand(const char *s,size_t n,mulib_json_error_t *e){mulib_json_t *v,*out;if(!s||n>16u*1024u*1024u){if(e){e->offset=0;e->line=e->column=1;e->message="invalid input or byte limit";}return NULL;}v=mulib_json_parse(s,n,e);if(!v)return NULL;out=mulib_jsonld_expand_tree_(v);mulib_json_destroy(v);if(!out&&e){e->offset=0;e->line=e->column=1;e->message="unsupported JSON-LD context or node form";}return out;}
char *mulib_jsonld_write_expanded(const mulib_json_t *v,int pretty){
    mulib_json_t *out;
    char *original,*normalized,*result=NULL;
    /* A supported expanded document is already the expansion fixed point.
     * Comparing compact serializations also rejects contexts, scalar property
     * values and node objects that expansion would silently transform. */
    if(mulib_json_typeof(v)!=MULIB_JSON_ARRAY)return NULL;
    out=mulib_jsonld_expand_tree_(v);
    if(!out)return NULL;
    original=mulib_json_stringify(v,0);
    normalized=mulib_json_stringify(out,0);
    if(original&&normalized&&!strcmp(original,normalized))
        result=pretty?mulib_json_stringify(v,1):original;
    if(result!=original)free(original);
    free(normalized);
    mulib_json_destroy(out);
    return result;
}
#ifdef __cplusplus
}
#endif
#endif
