/** @file mulib-exchange-json.h
 * @brief Strict, ordered JSON codec preserving number lexemes and duplicate members.
 * Unlike a double-only DOM, no decimal precision or key order is discarded.
 * C11/C++17; static inline plus MULIB_IMPL_UTF8 in one translation unit.
 */
#ifndef MULIB_EXCHANGE_JSON_H
#define MULIB_EXCHANGE_JSON_H
#include <inttypes.h>
#include <stdio.h>
#include "mulib-exchange-registry.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_ex_json_parser_ {
    const unsigned char *p; size_t n,pos,base_nodes,base_bytes;
    const mulib_ex_options *o;
    mulib_ex_arena *a;
} mulib_ex_json_parser_;
static inline void mulib_ex_json_ws_(mulib_ex_json_parser_ *p)
{
    while(p->pos<p->n) {
        unsigned char c=p->p[p->pos];
        if(c!=' '&&c!='\t'&&c!='\r'&&c!='\n') break;
        ++p->pos;
    }
}
static inline int mulib_ex_json_ch_(mulib_ex_json_parser_ *p,unsigned char c)
{ mulib_ex_json_ws_(p); if(p->pos==p->n||p->p[p->pos]!=c) return 0; ++p->pos; return 1; }
static inline mulib_ex_status mulib_ex_json_push_(mulib_ex_json_parser_ *p,mulib_ex_node n)
{
    if(p->a->node_count-p->base_nodes>=p->o->limits.max_nodes ||
       n.size>p->o->limits.max_bytes-(p->a->byte_count-p->base_bytes)) return MULIB_EX_LIMIT;
    return mulib_ex_push(p->a,n);
}
static inline int mulib_ex_json_u4_(mulib_ex_json_parser_ *p,uint32_t *out)
{
    uint32_t v=0; unsigned j,c;
    if(p->n-p->pos<4) return 0;
    for(j=0;j<4;++j) {
        c=p->p[p->pos++];
        if(c>='0'&&c<='9') c-='0';
        else if(c>='a'&&c<='f') c=c-'a'+10;
        else if(c>='A'&&c<='F') c=c-'A'+10;
        else return 0;
        v=(v<<4)|c;
    }
    *out=v; return 1;
}
static inline mulib_ex_status mulib_ex_json_string_(mulib_ex_json_parser_ *p)
{
    mulib_ex_node node; size_t begin=p->a->byte_count,used=0,n; unsigned char c,b[4]; uint32_t cp,lo;
    memset(&node,0,sizeof node); node.kind=MULIB_EX_TEXT;
    if(!mulib_ex_json_ch_(p,'"')) return MULIB_EX_SYNTAX;
    while(p->pos<p->n) {
        c=p->p[p->pos++]; n=1; b[0]=c;
        if(c=='"') {
            node.data=used?p->a->bytes+begin:NULL; node.size=used;
            if(used&&!mulib_utf8_validate(node.data,used)) return MULIB_EX_SYNTAX;
            return mulib_ex_json_push_(p,node);
        }
        if(c<32) return MULIB_EX_SYNTAX;
        if(c=='\\') {
            if(p->pos==p->n) return MULIB_EX_SYNTAX;
            c=p->p[p->pos++];
            switch(c) {
            case '"':case '\\':case '/': b[0]=c;break;
            case 'b':b[0]='\b';break; case 'f':b[0]='\f';break;
            case 'n':b[0]='\n';break; case 'r':b[0]='\r';break; case 't':b[0]='\t';break;
            case 'u':
                if(!mulib_ex_json_u4_(p,&cp)) return MULIB_EX_SYNTAX;
                if(cp>=0xd800&&cp<=0xdbff) {
                    if(p->n-p->pos<2||p->p[p->pos]!='\\'||p->p[p->pos+1]!='u') return MULIB_EX_SYNTAX;
                    p->pos+=2;
                    if(!mulib_ex_json_u4_(p,&lo)||lo<0xdc00||lo>0xdfff) return MULIB_EX_SYNTAX;
                    cp=0x10000+((cp-0xd800)<<10)+(lo-0xdc00);
                } else if(cp>=0xdc00&&cp<=0xdfff) return MULIB_EX_SYNTAX;
                n=mulib_utf8_encode(cp,b,sizeof b); if(!n) return MULIB_EX_SYNTAX; break;
            default:return MULIB_EX_SYNTAX;
            }
        }
        if(n>p->a->byte_cap-begin-used||n>p->o->limits.max_bytes-(begin-p->base_bytes)-used) return MULIB_EX_LIMIT;
        memcpy(p->a->bytes+begin+used,b,n); used+=n;
    }
    return MULIB_EX_SYNTAX;
}
static inline mulib_ex_status mulib_ex_json_value_(mulib_ex_json_parser_ *p,size_t depth)
{
    mulib_ex_node node; mulib_ex_status st; size_t index,start,children=0; unsigned char c,end;
    if(depth>=p->o->limits.max_depth) return MULIB_EX_LIMIT;
    mulib_ex_json_ws_(p); if(p->pos==p->n) return MULIB_EX_SYNTAX;
    c=p->p[p->pos]; memset(&node,0,sizeof node);
    if(c=='"') return mulib_ex_json_string_(p);
    if(c=='['||c=='{') {
        end=(unsigned char)(c=='['?']':'}'); ++p->pos; index=p->a->node_count;
        node.kind=c=='['?MULIB_EX_ARRAY:MULIB_EX_MAP;
        st=mulib_ex_json_push_(p,node); if(st) return st;
        if(!mulib_ex_json_ch_(p,end)) for(;;) {
            if(c=='{') {
                if(depth+1>=p->o->limits.max_depth) return MULIB_EX_LIMIT;
                st=mulib_ex_json_string_(p);if(st) return st;++children;
                if(!mulib_ex_json_ch_(p,':')) return MULIB_EX_SYNTAX;
            }
            st=mulib_ex_json_value_(p,depth+1);if(st) return st;++children;
            if(mulib_ex_json_ch_(p,end)) break;
            if(!mulib_ex_json_ch_(p,',')) return MULIB_EX_SYNTAX;
        }
        p->a->nodes[index].children=children; return MULIB_EX_OK;
    }
    if(c=='n'||c=='t'||c=='f') {
        const char *s=c=='n'?"null":c=='t'?"true":"false"; size_t len=strlen(s);
        if(len>p->n-p->pos||memcmp(p->p+p->pos,s,len)) return MULIB_EX_SYNTAX;
        p->pos+=len; node.kind=c=='n'?MULIB_EX_NULL:MULIB_EX_BOOL; node.u=(c=='t');
    } else {
        start=p->pos;
        while(p->pos<p->n) {
            unsigned char x=p->p[p->pos];
            if(!mulib_ex_digit(x)&&x!='.'&&x!='-'&&x!='+'&&x!='e'&&x!='E') break;
            ++p->pos;
        }
        node.kind=MULIB_EX_NUMBER; node.data=p->p+start;node.size=p->pos-start;
        if(!mulib_ex_number_valid(node.data,node.size)) return MULIB_EX_SYNTAX;
    }
    return mulib_ex_json_push_(p,node);
}
static inline mulib_ex_status mulib_ex_json_read(void *user,const unsigned char *p,size_t n,
    const mulib_ex_options *o,mulib_ex_arena *a,unsigned *loss)
{
    mulib_ex_arena t; mulib_ex_view v; mulib_ex_json_parser_ parser; mulib_ex_status st; (void)user;
    if(!mulib_ex_arena_valid(a)||!mulib_ex_options_valid(o)||(!p&&n)||!loss) return MULIB_EX_INVALID;
    if(n>o->limits.max_wire||n>o->limits.max_work) return MULIB_EX_LIMIT;
    t=*a; parser.p=p;parser.n=n;parser.pos=0;parser.base_nodes=t.node_count;parser.base_bytes=t.byte_count;parser.o=o;parser.a=&t;
    st=mulib_ex_json_value_(&parser,0);if(st) return st;
    mulib_ex_json_ws_(&parser);if(parser.pos!=n) return MULIB_EX_SYNTAX;
    v.nodes=t.nodes+a->node_count;v.count=t.node_count-a->node_count;
    st=mulib_ex_validate(v,&o->limits,NULL);if(st)return st;
    *a=t; *loss=0; return MULIB_EX_OK;
}
typedef struct mulib_ex_json_out_ { unsigned char *p; size_t pos,cap; unsigned loss; } mulib_ex_json_out_;
static inline mulib_ex_status mulib_ex_json_emit_(mulib_ex_json_out_ *w,const void *p,size_t n)
{
    if(n>w->cap-w->pos) return MULIB_EX_LIMIT;
    if(w->p&&n) memcpy(w->p+w->pos,p,n);
    w->pos+=n;return MULIB_EX_OK;
}
static inline mulib_ex_status mulib_ex_json_quote_(mulib_ex_json_out_ *w,const unsigned char *p,size_t n)
{
    size_t j; mulib_ex_status st; static const char hex[]="0123456789abcdef";
    st=mulib_ex_json_emit_(w,"\"",1);if(st)return st;
    for(j=0;j<n;++j) {
        unsigned char c=p[j]; char b[6];
        if(c=='"'||c=='\\') {b[0]='\\';b[1]=(char)c;st=mulib_ex_json_emit_(w,b,2);}
        else if(c<32) {b[0]='\\';b[1]='u';b[2]='0';b[3]='0';b[4]=hex[c>>4];b[5]=hex[c&15];st=mulib_ex_json_emit_(w,b,6);}
        else st=mulib_ex_json_emit_(w,p+j,1);
        if(st)return st;
    }
    return mulib_ex_json_emit_(w,"\"",1);
}
static inline mulib_ex_status mulib_ex_json_write_node_(mulib_ex_json_out_ *w,mulib_ex_view v,size_t *index)
{
    const mulib_ex_node *node=v.nodes+(*index)++; size_t j; int len; char num[64]; mulib_ex_status st;
    switch(node->kind) {
    case MULIB_EX_NULL:return mulib_ex_json_emit_(w,"null",4);
    case MULIB_EX_BOOL:return mulib_ex_json_emit_(w,node->u?"true":"false",node->u?4:5);
    case MULIB_EX_NUMBER:return mulib_ex_json_emit_(w,node->data,node->size);
    case MULIB_EX_TEXT:return mulib_ex_json_quote_(w,node->data,node->size);
    case MULIB_EX_I64:case MULIB_EX_U64:case MULIB_EX_NEGINT:case MULIB_EX_DECIMAL:
        w->loss|=MULIB_EX_LOSS_TYPE;
        if(node->kind==MULIB_EX_I64)len=snprintf(num,sizeof num,"%" PRId64,node->i);
        else if(node->kind==MULIB_EX_U64)len=snprintf(num,sizeof num,"%" PRIu64,node->u);
        else if(node->kind==MULIB_EX_NEGINT) {
            if(node->u==UINT64_MAX) return mulib_ex_json_emit_(w,"-18446744073709551616",21);
            len=snprintf(num,sizeof num,"-%" PRIu64,node->u+1);
        }
        else len=snprintf(num,sizeof num,"%" PRId64 "e%" PRId32,node->i,node->aux);
        if(len<0||(size_t)len>=sizeof num)return MULIB_EX_PROVIDER;
        return mulib_ex_json_emit_(w,num,(size_t)len);
    case MULIB_EX_ARRAY:case MULIB_EX_MAP:
        st=mulib_ex_json_emit_(w,node->kind==MULIB_EX_MAP?"{":"[",1);if(st)return st;
        for(j=0;j<node->children;++j) {
            if(j) {
                st=mulib_ex_json_emit_(w,node->kind==MULIB_EX_MAP&&j%2?":":",",1);if(st)return st;
            }
            if(node->kind==MULIB_EX_MAP&&!(j%2)&&v.nodes[*index].kind!=MULIB_EX_TEXT) return MULIB_EX_UNSUPPORTED;
            st=mulib_ex_json_write_node_(w,v,index);if(st)return st;
        }
        return mulib_ex_json_emit_(w,node->kind==MULIB_EX_MAP?"}":"]",1);
    default:return MULIB_EX_UNSUPPORTED;
    }
}
/* Preflight then write. Output may not overlap the tape or its slices.
 * Output is compact and deterministic, NOT JCS/RFC8785 canonical JSON. */
static inline mulib_ex_status mulib_ex_json_write(void *user,mulib_ex_view v,const mulib_ex_options *o,
    unsigned char *dst,size_t cap,size_t *written,unsigned *loss)
{
    mulib_ex_json_out_ w; size_t index=0; mulib_ex_status st; (void)user;
    if(!mulib_ex_options_valid(o)||(!dst&&cap)||!written||!loss) return MULIB_EX_INVALID;
    st=mulib_ex_validate(v,&o->limits,NULL);if(st)return st;
    w.p=NULL;w.pos=0;w.cap=cap<o->limits.max_wire?cap:o->limits.max_wire;w.loss=0;
    st=mulib_ex_json_write_node_(&w,v,&index);if(st)return st;
    if(w.loss&~o->allowed_loss)return MULIB_EX_LOSS;
    w.p=dst;w.pos=0;index=0;st=mulib_ex_json_write_node_(&w,v,&index);if(st)return st;
    *written=w.pos;*loss=w.loss;return MULIB_EX_OK;
}
static inline const mulib_ex_codec *mulib_ex_json_codec(void)
{
    static const mulib_ex_codec c={MULIB_EX_CODEC_ABI,
        MULIB_EX_CAP_TEXT|MULIB_EX_CAP_DECODE|MULIB_EX_CAP_ENCODE|MULIB_EX_CAP_ORDERED,
        "json-exact","RFC8259","application/json",NULL,mulib_ex_json_read,mulib_ex_json_write};
    return &c;
}
#ifdef __cplusplus
}
#endif
#endif
