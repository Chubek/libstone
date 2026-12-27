/** @file mulib-data-literal.h
 * Bounded, explicitly JSON-compatible textual exchange profiles.
 * Define MULIB_IMPL_DATA_LITERAL in one C11 TU. See manual/mulib-data-literal.md.
 */
#ifndef MULIB_DATA_LITERAL_H
#define MULIB_DATA_LITERAL_H
#include "mulib-json.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum mulib_data_literal_format {
    MULIB_LITERAL_JSONC, MULIB_LITERAL_JSON5, MULIB_LITERAL_EDN,
    MULIB_LITERAL_RON, MULIB_LITERAL_HOCON, MULIB_LITERAL_CUE,
    MULIB_LITERAL_NIX, MULIB_LITERAL_ION
} mulib_data_literal_format;
/* On error returns NULL and an optional byte-position diagnostic. Input is
 * never modified. Duplicate keys and unsupported semantic constructs fail. */
mulib_json_t *mulib_data_literal_parse(mulib_data_literal_format format,
    const char *input, size_t length, mulib_json_error_t *error);
/* malloc-owned NUL-terminated literal; NULL if not representable. */
char *mulib_data_literal_write(mulib_data_literal_format format,
                              const mulib_json_t *value);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_DATA_LITERAL) && !defined(MULIB_DATA_LITERAL_IMPLEMENTED)
#define MULIB_DATA_LITERAL_IMPLEMENTED
#include "mulib-strbuf.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#ifndef MULIB_LITERAL_MAX_DEPTH
#define MULIB_LITERAL_MAX_DEPTH 64u
#endif
#ifndef MULIB_LITERAL_MAX_BYTES
#define MULIB_LITERAL_MAX_BYTES (16u * 1024u * 1024u)
#endif
#ifndef MULIB_LITERAL_MAX_VALUES
#define MULIB_LITERAL_MAX_VALUES 100000u
#endif
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_literal_parser_ {
    const char *s; size_t n, p, count;
    mulib_data_literal_format f;
    const char *why; size_t at;
} mulib_literal_parser_;
static int mulib_literal_bad_(mulib_literal_parser_ *p, const char *why) {
    if (!p->why) { p->why=why; p->at=p->p; } return 0;
}
static int mulib_literal_peek_(const mulib_literal_parser_ *p) {
    return p->p<p->n ? (unsigned char)p->s[p->p] : -1;
}
static int mulib_literal_take_(mulib_literal_parser_ *p,int c) {
    if (mulib_literal_peek_(p)!=c) return 0;
    ++p->p; return 1;
}
static int mulib_literal_ws_(int c) { return c==' ' || c=='\t' || c=='\n' || c=='\r'; }
static int mulib_literal_alpha_(int c) { return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'; }
static int mulib_literal_digit_(int c) { return c>='0'&&c<='9'; }
static int mulib_literal_hex_(int c) {
    if (mulib_literal_digit_(c)) return c-'0';
    if (c>='a'&&c<='f') return c-'a'+10;
    if (c>='A'&&c<='F') return c-'A'+10;
    return -1;
}
static int mulib_literal_skip_(mulib_literal_parser_ *p, int *newline) {
    int c; if(newline)*newline=0;
    while((c=mulib_literal_peek_(p))>=0) {
        if (mulib_literal_ws_(c)||(p->f==MULIB_LITERAL_JSON5&&(c==11||c==12))||
            (p->f==MULIB_LITERAL_EDN&&c==',')) {
            if(newline&&(c=='\n'||c=='\r')) *newline=1;
            ++p->p;
        } else if ((p->f==MULIB_LITERAL_EDN&&c==';') ||
            ((p->f==MULIB_LITERAL_HOCON||p->f==MULIB_LITERAL_NIX)&&c=='#') ||
            (p->f!=MULIB_LITERAL_EDN&&p->f!=MULIB_LITERAL_NIX&&c=='/'&&p->p+1<p->n&&p->s[p->p+1]=='/')) {
            while ((c=mulib_literal_peek_(p))>=0&&c!='\n'&&c!='\r') ++p->p;
        } else if (p->f!=MULIB_LITERAL_EDN&&p->f!=MULIB_LITERAL_HOCON&&p->f!=MULIB_LITERAL_CUE&&c=='/'&&p->p+1<p->n&&p->s[p->p+1]=='*') {
            p->p+=2;
            while(p->p+1<p->n&&(p->s[p->p]!='*'||p->s[p->p+1]!='/')) {
                if(newline&&(p->s[p->p]=='\n'||p->s[p->p]=='\r')) *newline=1;
                ++p->p;
            }
            if(p->p+1>=p->n) return mulib_literal_bad_(p,"unterminated block comment");
            p->p+=2;
        } else break;
    }
    return !p->why;
}
static int mulib_literal_emit_hex_(mulib_strbuf_t *b, unsigned c) {
    static const char digits[]="0123456789abcdef";
    char seq[6]={'\\','u','0','0',digits[(c>>4)&15],digits[c&15]};
    return mulib_strbuf_append_n(b,seq,6);
}
/* Normalize supported escapes to JSON; the existing JSON decoder validates UTF-8
 * and surrogate pairing. Single quoted values are JSON5 strings only. */
static mulib_json_t *mulib_literal_string_(mulib_literal_parser_ *p) {
    int quote=mulib_literal_peek_(p),c,e,i,h; unsigned x; mulib_json_t *v=NULL;
    mulib_strbuf_t b; mulib_strbuf_init(&b);
    if(quote!='"'&&(quote!='\''||p->f!=MULIB_LITERAL_JSON5)) {
        mulib_literal_bad_(p,"expected quoted string"); return NULL;
    }
    ++p->p;
    if(!mulib_strbuf_putc(&b,'"')) goto oom;
    while((c=mulib_literal_peek_(p))>=0) {
        ++p->p;
        if(c==quote) {
            if(!mulib_strbuf_putc(&b,'"')) goto oom;
            v=mulib_json_parse(b.data,b.length,NULL);
            if(!v) mulib_literal_bad_(p,"invalid Unicode or string escape");
            goto out;
        }
        if(c<32) { mulib_literal_bad_(p,"control in string"); goto out; }
        if(p->f==MULIB_LITERAL_NIX&&c=='$'&&mulib_literal_peek_(p)=='{') {
            mulib_literal_bad_(p,"Nix interpolation is not literal data"); goto out;
        }
        if(c!='\\') {
            if(c=='"'&&!mulib_strbuf_putc(&b,'\\')) goto oom;
            if(!mulib_strbuf_putc(&b,(char)c)) goto oom;
            continue;
        }
        e=mulib_literal_peek_(p);
        if(e<0) break;
        ++p->p;
        if(p->f==MULIB_LITERAL_JSON5) {
            if(e=='\r'||e=='\n') { if(e=='\r')mulib_literal_take_(p,'\n'); continue; }
            if(e=='\'') { if(!mulib_strbuf_putc(&b,'\''))goto oom; continue; }
            if(e=='v'||e=='0'||e=='x') {
                x=e=='v'?11u:0u;
                if(e=='0'&&mulib_literal_digit_(mulib_literal_peek_(p))) { mulib_literal_bad_(p,"invalid zero escape");goto out; }
                if(e=='x') for(i=0;i<2;++i) {
                    h=mulib_literal_hex_(mulib_literal_peek_(p));
                    if(h<0){mulib_literal_bad_(p,"invalid hex escape");goto out;}
                    ++p->p;x=x*16u+(unsigned)h;
                }
                if(!mulib_literal_emit_hex_(&b,x))goto oom;
                continue;
            }
            if(e!='u'&&e!='"'&&e!='\\'&&e!='/'&&e!='b'&&e!='f'&&e!='n'&&e!='r'&&e!='t') {
                if(e<32||e>=128||mulib_literal_digit_(e)){mulib_literal_bad_(p,"unsupported escape");goto out;}
                if(!mulib_strbuf_putc(&b,(char)e))goto oom;
                continue;
            }
        }
        if(p->f==MULIB_LITERAL_RON&&e!='\"'&&e!='\\'&&e!='n'&&e!='r'&&e!='t') {mulib_literal_bad_(p,"unsupported RON escape");goto out;}
        if(p->f==MULIB_LITERAL_NIX&&e!='$'&&e!='"'&&e!='\\'&&e!='n'&&e!='r'&&e!='t') {
            mulib_literal_bad_(p,"unsupported Nix escape");goto out;
        }
        if(p->f==MULIB_LITERAL_NIX&&e=='$') { if(!mulib_strbuf_putc(&b,'$'))goto oom;continue; }
        if(!mulib_strbuf_putc(&b,'\\')||!mulib_strbuf_putc(&b,(char)e))goto oom;
        if(e=='u') for(i=0;i<4;++i) {
            c=mulib_literal_peek_(p); if(mulib_literal_hex_(c)<0){mulib_literal_bad_(p,"invalid Unicode escape");goto out;}
            ++p->p;if(!mulib_strbuf_putc(&b,(char)c))goto oom;
        }
    }
    mulib_literal_bad_(p,"unterminated string");goto out;
oom: mulib_literal_bad_(p,"out of memory");
out: mulib_strbuf_free(&b);return v;
}
static mulib_json_t *mulib_literal_num_(mulib_literal_parser_ *p) {
    size_t start=p->p, digits, end; int c,neg=0,h;
    mulib_strbuf_t b; mulib_json_t *v=NULL; uint64_t x=0;
    mulib_strbuf_init(&b);
    if(mulib_literal_take_(p,'-'))neg=1;
    else if(p->f==MULIB_LITERAL_JSON5||p->f==MULIB_LITERAL_EDN)mulib_literal_take_(p,'+');
    if(neg&&!mulib_strbuf_putc(&b,'-'))goto oom;
    if(p->f==MULIB_LITERAL_JSON5&&p->p+1<p->n&&p->s[p->p]=='0'&&(p->s[p->p+1]=='x'||p->s[p->p+1]=='X')) {
        p->p+=2; digits=p->p;
        while((h=mulib_literal_hex_(mulib_literal_peek_(p)))>=0) {
            if(x>(UINT64_C(9007199254740991)-(unsigned)h)/16u){mulib_literal_bad_(p,"hex integer exceeds exact JSON projection");goto out;}
            x=x*16u+(unsigned)h;++p->p;
        }
        if(p->p==digits){mulib_literal_bad_(p,"empty hex integer");goto out;}
        v=mulib_json_number(neg?-(double)x:(double)x); goto out;
    }
    digits=p->p;
    while(mulib_literal_digit_(mulib_literal_peek_(p))) ++p->p;
    end=p->p;
    if(end-digits>1&&p->s[digits]=='0'){mulib_literal_bad_(p,"leading zero");goto out;}
    if(end>digits) { if(!mulib_strbuf_append_n(&b,p->s+digits,end-digits))goto oom; }
    else if(p->f==MULIB_LITERAL_JSON5&&mulib_literal_peek_(p)=='.') { if(!mulib_strbuf_putc(&b,'0'))goto oom; }
    else { mulib_literal_bad_(p,"expected numeric value");goto out; }
    if(mulib_literal_take_(p,'.')) {
        if(!mulib_strbuf_putc(&b,'.'))goto oom;
        digits=p->p;
        while(mulib_literal_digit_(mulib_literal_peek_(p)))++p->p;
        if(p->p>digits) { if(!mulib_strbuf_append_n(&b,p->s+digits,p->p-digits))goto oom; }
        else if(p->f==MULIB_LITERAL_JSON5&&end>start&&mulib_literal_digit_(p->s[end-1])) { if(!mulib_strbuf_putc(&b,'0'))goto oom; }
        else { mulib_literal_bad_(p,"empty fractional part");goto out; }
    }
    c=mulib_literal_peek_(p);
    if(c=='e'||c=='E') {
        digits=p->p++; c=mulib_literal_peek_(p); if(c=='+'||c=='-')++p->p;
        end=p->p;while(mulib_literal_digit_(mulib_literal_peek_(p)))++p->p;
        if(end==p->p){mulib_literal_bad_(p,"empty exponent");goto out;}
        if(!mulib_strbuf_append_n(&b,p->s+digits,p->p-digits))goto oom;
    }
    v=mulib_json_parse(b.data,b.length,NULL);
    if(!v)mulib_literal_bad_(p,"number not representable in JSON projection");
    goto out;
oom:mulib_literal_bad_(p,"out of memory");
out:mulib_strbuf_free(&b);return v;
}
static mulib_json_t *mulib_literal_value_(mulib_literal_parser_ *,unsigned);
static int mulib_literal_sep_(mulib_literal_parser_ *p,int close,int object) {
    int nl=0; size_t before=p->p;
    if(!mulib_literal_skip_(p,&nl))return 0;
    if(mulib_literal_peek_(p)==close)return 1;
    if(p->f==MULIB_LITERAL_NIX) {
        if(!object&&p->p>before)return 1;
        return mulib_literal_bad_(p,"expected Nix list whitespace or closing delimiter");
    }
    if(p->f==MULIB_LITERAL_EDN) {
        if(p->p>before)return 1;
    } else if(mulib_literal_take_(p,',')) {
        if(!mulib_literal_skip_(p,NULL))return 0;
        if(p->f==MULIB_LITERAL_JSONC&&mulib_literal_peek_(p)==close)return mulib_literal_bad_(p,"trailing comma is not JSONC profile");
        return 1;
    } else if(nl&&(p->f==MULIB_LITERAL_HOCON||p->f==MULIB_LITERAL_CUE))return 1;
    return mulib_literal_bad_(p,"expected separator");
}
static mulib_json_t *mulib_literal_array_(mulib_literal_parser_ *p,unsigned depth) {
    mulib_json_t *v=mulib_json_new(MULIB_JSON_ARRAY),*a;
    if(!v){mulib_literal_bad_(p,"out of memory");return NULL;}
    ++p->p;
    if(!mulib_literal_skip_(p,NULL))goto fail;
    while(!mulib_literal_take_(p,']')) {
        a=mulib_literal_value_(p,depth+1);
        if(!a)goto fail;
        if(!mulib_json_append(v,a)){mulib_json_destroy(a);mulib_literal_bad_(p,"out of memory");goto fail;}
        if(!mulib_literal_sep_(p,']',0))goto fail;
    }
    return v;
fail:mulib_json_destroy(v);return NULL;
}
static mulib_json_t *mulib_literal_key_(mulib_literal_parser_ *p) {
    size_t start;int c=mulib_literal_peek_(p);
    if(c=='"'||(p->f==MULIB_LITERAL_JSON5&&c=='\''))return mulib_literal_string_(p);
    if(p->f==MULIB_LITERAL_JSONC||p->f==MULIB_LITERAL_EDN)return NULL;
    start=p->p;
    if(!mulib_literal_alpha_(c)&&!(p->f==MULIB_LITERAL_JSON5&&c=='$'))return NULL;
    do { ++p->p;c=mulib_literal_peek_(p); }
    while(mulib_literal_alpha_(c)||mulib_literal_digit_(c)||(p->f==MULIB_LITERAL_JSON5&&c=='$')||
          ((p->f==MULIB_LITERAL_HOCON||p->f==MULIB_LITERAL_NIX)&&c=='-'));
    return mulib_json_string_n(p->s+start,p->p-start);
}
static mulib_json_t *mulib_literal_object_(mulib_literal_parser_ *p,unsigned depth,int close,int wrapped) {
    mulib_json_t *v=mulib_json_new(MULIB_JSON_OBJECT),*k=NULL,*a=NULL;
    const char *key; size_t keyn,before; int c,nl=0;
    if(!v){mulib_literal_bad_(p,"out of memory");return NULL;}
    if(wrapped) ++p->p;
    if(!mulib_literal_skip_(p,NULL))goto fail;
    for(;;) {
        if(wrapped&&mulib_literal_take_(p,close))break;
        if(!wrapped&&mulib_literal_peek_(p)<0)break;
        k=mulib_literal_key_(p);
        if(!k){mulib_literal_bad_(p,"expected supported object key");goto fail;}
        key=mulib_json_text(k,&keyn);
        if(mulib_json_get_n(v,key,keyn)){mulib_literal_bad_(p,"duplicate key");goto fail;}
        before=p->p;
        if(!mulib_literal_skip_(p,NULL))goto fail;
        c=mulib_literal_peek_(p);
        if(p->f==MULIB_LITERAL_EDN) {
            if(p->p==before){mulib_literal_bad_(p,"EDN map requires separator");goto fail;}
        } else if(p->f==MULIB_LITERAL_NIX) {
            if(!mulib_literal_take_(p,'=')){mulib_literal_bad_(p,"expected assignment");goto fail;}
        } else if(c==':'||(p->f==MULIB_LITERAL_HOCON&&c=='='))++p->p;
        else {mulib_literal_bad_(p,"expected field separator");goto fail;}
        a=mulib_literal_value_(p,depth+1);if(!a)goto fail;
        if(!mulib_json_set_n(v,key,keyn,a)){mulib_literal_bad_(p,"out of memory");goto fail;}
        a=NULL;mulib_json_destroy(k);k=NULL;
        if(p->f==MULIB_LITERAL_NIX) {
            if(!mulib_literal_skip_(p,NULL)||!mulib_literal_take_(p,';')||!mulib_literal_skip_(p,NULL)){mulib_literal_bad_(p,"expected semicolon");goto fail;}
        } else if(!wrapped) {
            if(!mulib_literal_skip_(p,&nl))goto fail;
            if(mulib_literal_peek_(p)<0)break;
            if(mulib_literal_take_(p,',')){if(!mulib_literal_skip_(p,NULL))goto fail;}
            else if(!nl){mulib_literal_bad_(p,"expected newline or comma");goto fail;}
        } else if(!mulib_literal_sep_(p,close,1))goto fail;
    }
    return v;
fail:mulib_json_destroy(k);mulib_json_destroy(a);mulib_json_destroy(v);return NULL;
}
static mulib_json_t *mulib_literal_value_(mulib_literal_parser_ *p,unsigned depth) {
    int c;size_t start; mulib_json_t *v=NULL;
    if(depth>MULIB_LITERAL_MAX_DEPTH||++p->count>MULIB_LITERAL_MAX_VALUES){mulib_literal_bad_(p,"literal work limit");return NULL;}
    if(!mulib_literal_skip_(p,NULL))return NULL;
    c=mulib_literal_peek_(p);
    if(c=='{'||(c=='('&&p->f==MULIB_LITERAL_RON))return mulib_literal_object_(p,depth,c=='{'?'}':')',1);
    if(c=='[')return mulib_literal_array_(p,depth);
    if(c=='"'||(c=='\''&&p->f==MULIB_LITERAL_JSON5))return mulib_literal_string_(p);
    if(c=='-'||c=='+'||c=='.'||mulib_literal_digit_(c))return mulib_literal_num_(p);
    start=p->p;while(mulib_literal_alpha_(mulib_literal_peek_(p)))++p->p;
    if(p->p-start==4&&!memcmp(p->s+start,"true",4))v=mulib_json_bool(1);
    else if(p->p-start==5&&!memcmp(p->s+start,"false",5))v=mulib_json_bool(0);
    else if(p->p-start==4&&p->f!=MULIB_LITERAL_EDN&&p->f!=MULIB_LITERAL_RON&&!memcmp(p->s+start,"null",4))v=mulib_json_new(MULIB_JSON_NULL);
    else if(p->p-start==3&&p->f==MULIB_LITERAL_EDN&&!memcmp(p->s+start,"nil",3))v=mulib_json_new(MULIB_JSON_NULL);
    else if(p->p-start==4&&p->f==MULIB_LITERAL_RON&&!memcmp(p->s+start,"None",4))v=mulib_json_new(MULIB_JSON_NULL);
    if(!v)mulib_literal_bad_(p,"unsupported literal or out of memory");
    return v;
}
mulib_json_t *mulib_data_literal_parse(mulib_data_literal_format f,const char *s,size_t n,mulib_json_error_t *err) {
    mulib_literal_parser_ p={s,n,0,0,f,NULL,0};mulib_json_t *v=NULL;
    if(err){err->offset=0;err->line=1;err->column=1;err->message=NULL;}
    if(!s||n>MULIB_LITERAL_MAX_BYTES||f<MULIB_LITERAL_JSONC||f>MULIB_LITERAL_ION)mulib_literal_bad_(&p,"invalid argument or byte limit");
    else if(mulib_literal_skip_(&p,NULL)) {
        int c=mulib_literal_peek_(&p);
        /* HOCON and CUE allow an unwrapped root configuration object. */
        if((f==MULIB_LITERAL_HOCON||f==MULIB_LITERAL_CUE)&&c!='{'&&c!='['&&c!='-'&&!mulib_literal_digit_(c)) {
            mulib_literal_parser_ probe=p;mulib_json_t *k=mulib_literal_key_(&probe);
            if(k&&mulib_literal_skip_(&probe,NULL)&&(mulib_literal_peek_(&probe)==':'||(f==MULIB_LITERAL_HOCON&&mulib_literal_peek_(&probe)=='=')))v=mulib_literal_object_(&p,0,-1,0);
            else v=mulib_literal_value_(&p,0);
            mulib_json_destroy(k);
        } else v=mulib_literal_value_(&p,0);
        if(v&&(!mulib_literal_skip_(&p,NULL)||p.p!=p.n)){mulib_literal_bad_(&p,"trailing bytes");mulib_json_destroy(v);v=NULL;}
    }
    if(!v&&err) {
        size_t i;err->offset=p.at;err->message=p.why?p.why:"invalid literal";
        if(s&&n<=MULIB_LITERAL_MAX_BYTES)for(i=0;i<p.at&&i<n;++i) {
            if(s[i]=='\n'){++err->line;err->column=1;}else ++err->column;
        }
    }
    return v;
}
static int mulib_literal_write_(mulib_data_literal_format f,const mulib_json_t *v,mulib_strbuf_t *b,unsigned depth);
static int mulib_literal_qwrite_(mulib_data_literal_format f,const char *s,size_t n,mulib_strbuf_t *b) {
    size_t i; int c;
    if(!mulib_strbuf_putc(b,'"'))return 0;
    for(i=0;i<n;++i) {
        c=(unsigned char)s[i];
        if(c=='"'||c=='\\'||(f==MULIB_LITERAL_NIX&&c=='$'&&i+1<n&&s[i+1]=='{')) { if(!mulib_strbuf_putc(b,'\\')||!mulib_strbuf_putc(b,(char)c))return 0; }
        else if(c=='\n'||c=='\r'||c=='\t') { if(!mulib_strbuf_putc(b,'\\')||!mulib_strbuf_putc(b,c=='\n'?'n':c=='\r'?'r':'t'))return 0; }
        else if(c<32) {
            if(f==MULIB_LITERAL_NIX||f==MULIB_LITERAL_RON)return 0;
            if(!mulib_literal_emit_hex_(b,(unsigned)c))return 0;
        } else if(!mulib_strbuf_putc(b,(char)c))return 0;
    }
    return mulib_strbuf_putc(b,'"');
}
static int mulib_literal_write_(mulib_data_literal_format f,const mulib_json_t *v,mulib_strbuf_t *b,unsigned depth) {
    mulib_json_type t=mulib_json_typeof(v);size_t i,n,len;const char *s;char *raw;int ok;
    if(depth>MULIB_LITERAL_MAX_DEPTH)return 0;
    if(t==MULIB_JSON_NULL) return mulib_strbuf_append(b,f==MULIB_LITERAL_EDN?"nil":f==MULIB_LITERAL_RON?"None":"null");
    if(t==MULIB_JSON_STRING) { s=mulib_json_text(v,&len);return mulib_literal_qwrite_(f,s,len,b); }
    if(t==MULIB_JSON_ARRAY||t==MULIB_JSON_OBJECT) {
        n=mulib_json_size(v);if(!mulib_strbuf_putc(b,t==MULIB_JSON_ARRAY?'[':'{'))return 0;
        for(i=0;i<n;++i) {
            if(i&&!mulib_strbuf_putc(b,(f==MULIB_LITERAL_EDN||f==MULIB_LITERAL_NIX)?' ':','))return 0;
            if(t==MULIB_JSON_OBJECT) {
                s=mulib_json_key(v,i,&len);if(!mulib_literal_qwrite_(f,s,len,b))return 0;
                if(!mulib_strbuf_putc(b,f==MULIB_LITERAL_EDN?' ':f==MULIB_LITERAL_NIX?'=':':'))return 0;
            }
            if(!mulib_literal_write_(f,mulib_json_at(v,i),b,depth+1))return 0;
            if(t==MULIB_JSON_OBJECT&&f==MULIB_LITERAL_NIX&&!mulib_strbuf_putc(b,';'))return 0;
        }
        return mulib_strbuf_putc(b,t==MULIB_JSON_ARRAY?']':'}');
    }
    raw=mulib_json_stringify(v,0);if(!raw)return 0;
    ok=mulib_strbuf_append(b,raw);free(raw);return ok;
}
char *mulib_data_literal_write(mulib_data_literal_format f,const mulib_json_t *v) {
    mulib_strbuf_t b;mulib_strbuf_init(&b);
    if(f<MULIB_LITERAL_JSONC||f>MULIB_LITERAL_ION||!mulib_literal_write_(f,v,&b,0)||b.length>MULIB_LITERAL_MAX_BYTES){mulib_strbuf_free(&b);return NULL;}
    return b.data;
}
#ifdef __cplusplus
}
#endif
#endif
