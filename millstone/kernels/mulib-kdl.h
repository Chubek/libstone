/** @file mulib-kdl.h KDL v2 line/semicolon node document profile. */
#ifndef MULIB_KDL_H
#define MULIB_KDL_H
#include "mulib-json.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Document: array of nodes, each an object with name, arguments, properties,
 * and children. Values are finite JSON primitives. Returns owned tree. */
mulib_json_t *mulib_kdl_parse(const char *text,size_t length,mulib_json_error_t *error);
/* Serialize the document profile with quoted names and strings. */
char *mulib_kdl_write(const mulib_json_t *document);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_KDL) && !defined(MULIB_KDL_IMPLEMENTED)
#define MULIB_KDL_IMPLEMENTED
#include "mulib-strbuf.h"
#include "mulib-utf8.h"
#include <stdlib.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_kdl_scan_ {const char *s;size_t p,n,count;} mulib_kdl_scan_;
static int mulib_kdl_peek_(const mulib_kdl_scan_ *a){return a->p<a->n?(unsigned char)a->s[a->p]:-1;}
static int mulib_kdl_hspace_(mulib_kdl_scan_ *a){size_t p=a->p;while(mulib_kdl_peek_(a)==' '||mulib_kdl_peek_(a)=='\t')++a->p;return p!=a->p;}
static int mulib_kdl_comment_(mulib_kdl_scan_ *a){if(a->n-a->p>=2&&a->s[a->p]=='/'&&a->s[a->p+1]=='/') {while(a->p<a->n&&a->s[a->p]!='\r'&&a->s[a->p]!='\n')++a->p;return 1;}return 0;}
static void mulib_kdl_space_(mulib_kdl_scan_ *a){int c;for(;;){mulib_kdl_hspace_(a);if(mulib_kdl_comment_(a))continue;c=mulib_kdl_peek_(a);if(c=='\r'||c=='\n'||c==';')++a->p;else break;}}
static int mulib_kdl_ident_(int c){return(c>='A'&&c<='Z')||(c>='a'&&c<='z')||c=='_'||(c>='0'&&c<='9')||c=='-';}
static int mulib_kdl_alpha_(int c){return(c>='A'&&c<='Z')||(c>='a'&&c<='z')||c=='_';}
static int mulib_kdl_eq_(const char *s,size_t n,const char *t){return n==strlen(t)&&!memcmp(s,t,n);}
static mulib_json_t *mulib_kdl_atom_(mulib_kdl_scan_ *a,int name){
    size_t p=a->p,n;int c=mulib_kdl_peek_(a);mulib_json_t *v;
    if(c=='"'){
        ++a->p;
        while((c=mulib_kdl_peek_(a))>=0&&c!='"'){
            ++a->p;if(c=='\\'){c=mulib_kdl_peek_(a);if(c!='"'&&c!='\\'&&c!='n'&&c!='r'&&c!='t'&&c!='b'&&c!='f')return NULL;++a->p;}else if(c<32)return NULL;
        }
        if(c!='"')return NULL;
        ++a->p;return mulib_json_parse(a->s+p,a->p-p,NULL);
    }
    while((c=mulib_kdl_peek_(a))>=0&&c!=' '&&c!='\t'&&c!='\n'&&c!='\r'&&c!=';'&&c!='{'&&c!='}'&&c!='='&&c!='/')++a->p;
    n=a->p-p;if(!n)return NULL;
    if(!name){
        if(mulib_kdl_eq_(a->s+p,n,"#true"))return mulib_json_bool(1);
        if(mulib_kdl_eq_(a->s+p,n,"#false"))return mulib_json_bool(0);
        if(mulib_kdl_eq_(a->s+p,n,"#null"))return mulib_json_new(MULIB_JSON_NULL);
        if((a->s[p]>='0'&&a->s[p]<='9')||a->s[p]=='-'){
            v=mulib_json_parse(a->s+p,n,NULL);if(v&&mulib_json_typeof(v)==MULIB_JSON_NUMBER)return v;mulib_json_destroy(v);return NULL;
        }
    }
    if(!mulib_kdl_alpha_((unsigned char)a->s[p])||mulib_kdl_eq_(a->s+p,n,"true")||mulib_kdl_eq_(a->s+p,n,"false")||mulib_kdl_eq_(a->s+p,n,"null")||mulib_kdl_eq_(a->s+p,n,"inf")||mulib_kdl_eq_(a->s+p,n,"nan"))return NULL;
    for(size_t i=0;i<n;++i)if(!mulib_kdl_ident_((unsigned char)a->s[p+i]))return NULL;
    return mulib_json_string_n(a->s+p,n);
}
static mulib_json_t *mulib_kdl_doc_(mulib_kdl_scan_ *,unsigned,int);
static mulib_json_t *mulib_kdl_node_(mulib_kdl_scan_ *a,unsigned depth){
    mulib_json_t *node=NULL,*name=NULL,*args=NULL,*props=NULL,*children=NULL,*atom=NULL,*val=NULL;
    int c,space;size_t before,kn;const char *k;int child=0;
    if(++a->count>100000u)return NULL;
    node=mulib_json_new(MULIB_JSON_OBJECT);name=mulib_kdl_atom_(a,1);args=mulib_json_new(MULIB_JSON_ARRAY);props=mulib_json_new(MULIB_JSON_OBJECT);
    if(!node||!name||!args||!props)goto fail;
    for(;;){
        space=mulib_kdl_hspace_(a);c=mulib_kdl_peek_(a);
        if(c<0||c=='\n'||c=='\r'||c==';'||c=='}'||mulib_kdl_comment_(a))break;
        if(child)goto fail;
        if(c=='{'){
            ++a->p;children=mulib_kdl_doc_(a,depth+1,1);if(!children)goto fail;child=1;continue;
        }
        if(!space)goto fail;
        atom=mulib_kdl_atom_(a,0);if(!atom)goto fail;
        before=a->p;mulib_kdl_hspace_(a);
        if(mulib_kdl_peek_(a)=='='){
            ++a->p;mulib_kdl_hspace_(a);k=mulib_json_text(atom,&kn);
            if(!k||mulib_json_get_n(props,k,kn))goto fail;
            val=mulib_kdl_atom_(a,0);if(!val||!mulib_json_set_n(props,k,kn,val))goto fail;
            val=NULL;mulib_json_destroy(atom);atom=NULL;
        }else{
            a->p=before;if(!mulib_json_append(args,atom))goto fail;atom=NULL;
        }
    }
    if(!children)children=mulib_json_new(MULIB_JSON_ARRAY);
    if(!children||!mulib_json_set(node,"name",name))goto fail;
    name=NULL;if(!mulib_json_set(node,"arguments",args))goto fail;
    args=NULL;if(!mulib_json_set(node,"properties",props))goto fail;
    props=NULL;if(!mulib_json_set(node,"children",children))goto fail;
    return node;
fail:mulib_json_destroy(node);mulib_json_destroy(name);mulib_json_destroy(args);mulib_json_destroy(props);mulib_json_destroy(children);mulib_json_destroy(atom);mulib_json_destroy(val);return NULL;
}
static mulib_json_t *mulib_kdl_doc_(mulib_kdl_scan_ *a,unsigned depth,int nested){
    mulib_json_t *doc,*v;int c;
    if(depth>64u)return NULL;
    doc=mulib_json_new(MULIB_JSON_ARRAY);if(!doc)return NULL;
    for(;;){
        mulib_kdl_space_(a);c=mulib_kdl_peek_(a);
        if(c=='}'&&nested){++a->p;return doc;}
        if(c<0&&!nested)return doc;
        if(c<0||c=='}')break;
        v=mulib_kdl_node_(a,depth);if(!v)break;
        if(!mulib_json_append(doc,v)){mulib_json_destroy(v);break;}
    }
    mulib_json_destroy(doc);return NULL;
}
mulib_json_t *mulib_kdl_parse(const char *s,size_t n,mulib_json_error_t *e){
    mulib_kdl_scan_ a={s,0,n,0};mulib_json_t *doc=NULL;size_t i;
    if(s&&n<=16u*1024u*1024u){
        while(a.p<n){
            uint32_t c;size_t used;
            if(!mulib_utf8_decode((const unsigned char *)s+a.p,n-a.p,&c,&used)||!c)break;
            a.p+=used;
        }
        if(a.p==n){a.p=0;doc=mulib_kdl_doc_(&a,0,0);}
    }
    if(e){e->offset=a.p;e->line=1;e->column=1;e->message=doc?NULL:"invalid or unsupported KDL node profile";for(i=0;i<a.p;++i){if(s[i]=='\r'){++e->line;e->column=1;if(i+1<a.p&&s[i+1]=='\n')++i;}else if(s[i]=='\n'){++e->line;e->column=1;}else ++e->column;}}
    return doc;
}
static int mulib_kdl_write_atom_(mulib_strbuf_t *b,const mulib_json_t *v){
    mulib_json_type t=mulib_json_typeof(v);char *s;int ok;
    if(t==MULIB_JSON_NULL)return mulib_strbuf_append(b,"#null");
    if(t==MULIB_JSON_BOOL)return mulib_strbuf_append(b,mulib_json_boolean(v)?"#true":"#false");
    if(t!=MULIB_JSON_NUMBER&&t!=MULIB_JSON_STRING)return 0;
    s=mulib_json_stringify(v,0);if(!s)return 0;
    /* JSON's control Unicode escapes differ from KDL v2. Reject these. */
    if(t==MULIB_JSON_STRING){size_t len;const char *p=mulib_json_text(v,&len);for(size_t i=0;i<len;++i)if((unsigned char)p[i]<32&&p[i]!='\t'&&p[i]!='\n'&&p[i]!='\r'&&p[i]!='\b'&&p[i]!='\f'){free(s);return 0;}}
    ok=mulib_strbuf_append(b,s);free(s);return ok;
}
static int mulib_kdl_emit_(mulib_strbuf_t *b,const mulib_json_t *doc,unsigned d,size_t *count){
    size_t i,j,n;const char *key;mulib_json_t *node,*name,*args,*props,*children,*k;int ok;
    if(d>64u||mulib_json_typeof(doc)!=MULIB_JSON_ARRAY)return 0;
    for(i=0;i<mulib_json_size(doc);++i){
        if(++*count>100000u||b->length>16u*1024u*1024u)return 0;
        node=mulib_json_at(doc,i);name=mulib_json_get(node,"name");args=mulib_json_get(node,"arguments");props=mulib_json_get(node,"properties");children=mulib_json_get(node,"children");
        if(mulib_json_typeof(node)!=MULIB_JSON_OBJECT||mulib_json_size(node)!=4||mulib_json_typeof(name)!=MULIB_JSON_STRING||mulib_json_typeof(args)!=MULIB_JSON_ARRAY||mulib_json_typeof(props)!=MULIB_JSON_OBJECT||mulib_json_typeof(children)!=MULIB_JSON_ARRAY)return 0;
        for(j=0;j<d;++j)if(!mulib_strbuf_append(b,"  "))return 0;
        if(!mulib_kdl_write_atom_(b,name))return 0;
        for(j=0;j<mulib_json_size(args);++j)if(!mulib_strbuf_putc(b,' ')||!mulib_kdl_write_atom_(b,mulib_json_at(args,j)))return 0;
        for(j=0;j<mulib_json_size(props);++j){key=mulib_json_key(props,j,&n);k=mulib_json_string_n(key,n);if(!k)return 0;ok=mulib_strbuf_putc(b,' ')&&mulib_kdl_write_atom_(b,k)&&mulib_strbuf_putc(b,'=')&&mulib_kdl_write_atom_(b,mulib_json_at(props,j));mulib_json_destroy(k);if(!ok)return 0;}
        if(mulib_json_size(children)){
            if(!mulib_strbuf_append(b," {\n")||!mulib_kdl_emit_(b,children,d+1,count))return 0;
            for(j=0;j<d;++j)if(!mulib_strbuf_append(b,"  "))return 0;
            if(!mulib_strbuf_putc(b,'}'))return 0;
        }
        if(!mulib_strbuf_putc(b,'\n'))return 0;
    }
    return 1;
}
char *mulib_kdl_write(const mulib_json_t *doc){mulib_strbuf_t b;size_t count=0;mulib_strbuf_init(&b);if(!mulib_strbuf_append(&b,"")||!mulib_kdl_emit_(&b,doc,0,&count)||b.length>16u*1024u*1024u){mulib_strbuf_free(&b);return NULL;}if(!b.data){b.data=(char *)malloc(1);if(b.data)*b.data=0;}return b.data;}
#ifdef __cplusplus
}
#endif
#endif
