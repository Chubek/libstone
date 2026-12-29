/** @file mulib-exchange-binary.h
 * @brief Native typed exchange-registry CBOR and MessagePack adapters; no JSON intermediate.
 * Uses the native borrowed item readers, including typed integer, byte, tag,
 * extension, simple and IEEE floating-point representations.
 */
#ifndef MULIB_EXCHANGE_BINARY_H
#define MULIB_EXCHANGE_BINARY_H
#include "mulib-cbor-native.h"
#include "mulib-messagepack-native.h"
#include "mulib-exchange-registry.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_ex_bin_reader_ {
    mulib_ex_arena *a; const mulib_ex_options *o;
    size_t base_nodes,base_bytes,work;
    int mp;
} mulib_ex_bin_reader_;
static inline mulib_ex_status mulib_ex_bin_push_(mulib_ex_bin_reader_ *s,mulib_ex_node n)
{
    if(s->a->node_count-s->base_nodes>=s->o->limits.max_nodes||
       n.size>s->o->limits.max_bytes-(s->a->byte_count-s->base_bytes))return MULIB_EX_LIMIT;
    return mulib_ex_push(s->a,n);
}
static inline mulib_ex_status mulib_ex_bin_read_one_(mulib_ex_bin_reader_ *s,mulib_bin_cursor *c,size_t depth)
{
    mulib_bin_item i,chunk; mulib_ex_node node; mulib_bin_cursor children;
    size_t j,begin,used=0;mulib_ex_status st;
    if(depth>=s->o->limits.max_depth)return MULIB_EX_LIMIT;
    if(!(s->mp?mulib_messagepack_native_next(c,&i):mulib_cbor_native_next(c,&i)))return MULIB_EX_SYNTAX;
    if(i.encoded.length>s->work)return MULIB_EX_LIMIT;
    s->work-=i.encoded.length;
    memset(&node,0,sizeof node);
    switch(i.kind) {
    case MULIB_BIN_NULL:node.kind=MULIB_EX_NULL;break;
    case MULIB_BIN_BOOL:node.kind=MULIB_EX_BOOL;node.u=i.number;break;
    case MULIB_BIN_UINT:node.kind=MULIB_EX_U64;node.u=i.number;break;
    case MULIB_BIN_NINT:
        if(s->mp) {node.kind=MULIB_EX_I64;node.i=-(int64_t)(UINT64_MAX-i.number)-1;}
        else if(i.number<=INT64_MAX){node.kind=MULIB_EX_I64;node.i=-(int64_t)i.number-1;}
        else {node.kind=MULIB_EX_NEGINT;node.u=i.number;}
        break;
    case MULIB_BIN_FLOAT:
        node.kind=i.tag==16?MULIB_EX_F16_BITS:i.tag==32?MULIB_EX_F32_BITS:MULIB_EX_F64_BITS;node.u=i.number;break;
    case MULIB_BIN_SIMPLE:node.kind=MULIB_EX_SIMPLE;node.u=i.number;break;
    case MULIB_BIN_EXT:node.kind=MULIB_EX_EXTENSION;node.u=i.tag;node.data=i.payload.data;node.size=i.payload.length;break;
    case MULIB_BIN_BYTES:case MULIB_BIN_TEXT:
        node.kind=i.kind==MULIB_BIN_BYTES?MULIB_EX_BYTES:MULIB_EX_TEXT;
        if(!s->mp&&i.tag==UINT64_MAX) {
            children=mulib_bin_cursor_make(i.payload.data,i.payload.length);begin=s->a->byte_count;
            while(children.offset<children.input.length) {
                if(!mulib_cbor_native_next(&children,&chunk))return MULIB_EX_SYNTAX;
                if(chunk.encoded.length>s->work)return MULIB_EX_LIMIT;
                s->work-=chunk.encoded.length;
                if(chunk.payload.length>s->a->byte_cap-begin-used||
                   chunk.payload.length>s->o->limits.max_bytes-(begin-s->base_bytes)-used)return MULIB_EX_LIMIT;
                if(chunk.payload.length)memmove(s->a->bytes+begin+used,chunk.payload.data,chunk.payload.length);
                used+=chunk.payload.length;
            }
            node.data=used?s->a->bytes+begin:NULL;node.size=used;
        } else {node.data=i.payload.data;node.size=i.payload.length;}
        break;
    case MULIB_BIN_ARRAY:case MULIB_BIN_MAP:case MULIB_BIN_TAG:
        if(i.kind==MULIB_BIN_TAG){node.kind=MULIB_EX_TAG;node.u=i.number;node.children=1;}
        else {
            if(i.number>SIZE_MAX/(i.kind==MULIB_BIN_MAP?2u:1u))return MULIB_EX_LIMIT;
            node.kind=i.kind==MULIB_BIN_MAP?MULIB_EX_MAP:MULIB_EX_ARRAY;
            node.children=(size_t)i.number*(i.kind==MULIB_BIN_MAP?2u:1u);
        }
        st=mulib_ex_bin_push_(s,node);if(st)return st;
        children=mulib_bin_cursor_make(i.payload.data,i.payload.length);
        for(j=0;j<node.children;++j){st=mulib_ex_bin_read_one_(s,&children,depth+1);if(st)return st;}
        return children.offset==children.input.length?MULIB_EX_OK:MULIB_EX_SYNTAX;
    default:return MULIB_EX_UNSUPPORTED;
    }
    return mulib_ex_bin_push_(s,node);
}
static inline mulib_ex_status mulib_ex_bin_read_(int mp,const unsigned char *p,size_t n,
    const mulib_ex_options *o,mulib_ex_arena *a,unsigned *loss)
{
    mulib_ex_arena t;mulib_ex_view v;mulib_ex_bin_reader_ r;mulib_bin_cursor c;mulib_ex_status st;
    if(!mulib_ex_arena_valid(a)||!mulib_ex_options_valid(o)||(!p&&n)||!loss)return MULIB_EX_INVALID;
    if(n>o->limits.max_wire||n>o->limits.max_work)return MULIB_EX_LIMIT;
    t=*a;r.a=&t;r.o=o;r.base_nodes=t.node_count;r.base_bytes=t.byte_count;r.work=o->limits.max_work;r.mp=mp;
    c=mulib_bin_cursor_make(p,n);st=mulib_ex_bin_read_one_(&r,&c,0);if(st)return st;
    if(c.offset!=n)return MULIB_EX_SYNTAX;
    v.nodes=t.nodes+a->node_count;v.count=t.node_count-a->node_count;
    st=mulib_ex_validate(v,&o->limits,NULL);if(st)return st;
    *a=t;*loss=0;return MULIB_EX_OK;
}
static inline mulib_ex_status mulib_ex_cbor_read(void *u,const unsigned char *p,size_t n,const mulib_ex_options *o,mulib_ex_arena *a,unsigned *loss)
{(void)u;return mulib_ex_bin_read_(0,p,n,o,a,loss);}
static inline mulib_ex_status mulib_ex_msgpack_read(void *u,const unsigned char *p,size_t n,const mulib_ex_options *o,mulib_ex_arena *a,unsigned *loss)
{(void)u;return mulib_ex_bin_read_(1,p,n,o,a,loss);}

typedef struct mulib_ex_bin_out_ {unsigned char *p;size_t pos,cap;unsigned loss;int mp;} mulib_ex_bin_out_;
static inline mulib_ex_status mulib_ex_bin_emit_(mulib_ex_bin_out_ *w,const void *p,size_t n)
{
    if(n>w->cap-w->pos)return MULIB_EX_LIMIT;
    if(w->p&&n)memcpy(w->p+w->pos,p,n);
    w->pos+=n;return MULIB_EX_OK;
}
static inline mulib_ex_status mulib_ex_bin_head_(mulib_ex_bin_out_ *w,unsigned tag,uint64_t v,unsigned width)
{
    unsigned char b[9];unsigned j;b[0]=(unsigned char)tag;
    for(j=0;j<width;++j)b[j+1]=(unsigned char)(v>>(8*(width-1-j)));
    return mulib_ex_bin_emit_(w,b,width+1);
}
static inline mulib_ex_status mulib_ex_bin_cbor_head_(mulib_ex_bin_out_ *w,unsigned major,uint64_t u)
{
    unsigned n=u<24?0:u<=UINT8_MAX?1:u<=UINT16_MAX?2:u<=UINT32_MAX?4:8;
    unsigned tag=(major<<5)|(n==0?(unsigned)u:n==1?24:n==2?25:n==4?26:27);
    return mulib_ex_bin_head_(w,tag,u,n);
}
static inline mulib_ex_status mulib_ex_bin_mp_int_(mulib_ex_bin_out_ *w,int negative,uint64_t u)
{
    if(negative) {
        return u>=UINT64_MAX-31?mulib_ex_bin_head_(w,(unsigned char)u,0,0):
            u>=UINT64_MAX-127?mulib_ex_bin_head_(w,0xd0,u,1):
            u>=UINT64_MAX-32767?mulib_ex_bin_head_(w,0xd1,u,2):
            u>=UINT64_MAX-UINT32_C(2147483647)?mulib_ex_bin_head_(w,0xd2,u,4):
            mulib_ex_bin_head_(w,0xd3,u,8);
    }
    return u<128?mulib_ex_bin_head_(w,(unsigned)u,0,0):
        u<=UINT8_MAX?mulib_ex_bin_head_(w,0xcc,u,1):
        u<=UINT16_MAX?mulib_ex_bin_head_(w,0xcd,u,2):
        u<=UINT32_MAX?mulib_ex_bin_head_(w,0xce,u,4):mulib_ex_bin_head_(w,0xcf,u,8);
}
/* Integer decimal lexemes only, with exact uint64 magnitude. Negative zero
 * and exponent/decimal lexemes are not silently coerced. */
static inline int mulib_ex_bin_lexint_(const mulib_ex_node *node,int *negative,uint64_t *u)
{
    size_t j=0;uint64_t x=0;unsigned d;
    *negative=node->data[0]=='-';if(*negative)++j;
    for(;j<node->size;++j) {
        if(!mulib_ex_digit(node->data[j]))return 0;
        d=node->data[j]-'0';if(x>(UINT64_MAX-d)/10)return 0;x=x*10+d;
    }
    if(*negative&&!x)return 0;
    *u=x;return 1;
}
static inline mulib_ex_status mulib_ex_bin_write_node_(mulib_ex_bin_out_ *w,mulib_ex_view v,size_t *idx)
{
    const mulib_ex_node *n=v.nodes+(*idx)++;uint64_t u=n->u;size_t j,count;
    unsigned tag,width;int neg;mulib_ex_status st;
    switch(n->kind) {
    case MULIB_EX_NULL:return mulib_ex_bin_head_(w,w->mp?0xc0:0xf6,0,0);
    case MULIB_EX_BOOL:return mulib_ex_bin_head_(w,(w->mp?0xc2:0xf4)+(unsigned)u,0,0);
    case MULIB_EX_NUMBER:
        if(!w->mp&&n->size==21&&!memcmp(n->data,"-18446744073709551616",21)) {
            w->loss|=MULIB_EX_LOSS_TYPE;
            return mulib_ex_bin_cbor_head_(w,1,UINT64_MAX);
        }
        if(!mulib_ex_bin_lexint_(n,&neg,&u))return MULIB_EX_UNSUPPORTED;
        w->loss|=MULIB_EX_LOSS_TYPE;
        if(w->mp) {
            if(neg&&u>UINT64_C(0x8000000000000000))return MULIB_EX_UNSUPPORTED;
            return mulib_ex_bin_mp_int_(w,neg,neg?UINT64_C(0)-u:u);
        }
        return mulib_ex_bin_cbor_head_(w,neg?1u:0u,neg?u-1:u);
    case MULIB_EX_I64:
        if(n->i>=0)w->loss|=MULIB_EX_LOSS_TYPE;
        return w->mp?mulib_ex_bin_mp_int_(w,n->i<0,(uint64_t)n->i):
            mulib_ex_bin_cbor_head_(w,n->i<0?1u:0u,n->i<0?(uint64_t)(-(n->i+1)):(uint64_t)n->i);
    case MULIB_EX_U64:return w->mp?mulib_ex_bin_mp_int_(w,0,u):mulib_ex_bin_cbor_head_(w,0,u);
    case MULIB_EX_NEGINT:return w->mp?MULIB_EX_UNSUPPORTED:mulib_ex_bin_cbor_head_(w,1,u);
    case MULIB_EX_F16_BITS:case MULIB_EX_F32_BITS:case MULIB_EX_F64_BITS:
        width=n->kind==MULIB_EX_F16_BITS?2:n->kind==MULIB_EX_F32_BITS?4:8;
        if(w->mp&&width==2)return MULIB_EX_UNSUPPORTED;
        tag=w->mp?(width==4?0xca:0xcb):(width==2?0xf9:width==4?0xfa:0xfb);
        return mulib_ex_bin_head_(w,tag,u,width);
    case MULIB_EX_SIMPLE:
        if(w->mp)return MULIB_EX_UNSUPPORTED;
        return u<24?mulib_ex_bin_head_(w,0xe0|(unsigned)u,0,0):mulib_ex_bin_head_(w,0xf8,u,1);
    case MULIB_EX_TEXT:case MULIB_EX_BYTES:case MULIB_EX_EXTENSION:
        if(!w->mp) {
            if(n->kind==MULIB_EX_EXTENSION)return MULIB_EX_UNSUPPORTED;
            st=mulib_ex_bin_cbor_head_(w,n->kind==MULIB_EX_TEXT?3:2,n->size);
        } else {
            if(n->size>UINT32_MAX)return MULIB_EX_UNSUPPORTED;
            if(n->kind==MULIB_EX_TEXT && n->size<32)st=mulib_ex_bin_head_(w,0xa0|(unsigned)n->size,0,0);
            else if(n->kind==MULIB_EX_EXTENSION &&
                    (tag=mulib_messagepack_native_fixext_(n->size))!=0)
                st=mulib_ex_bin_head_(w,tag,u,1);
            else {
                tag=n->kind==MULIB_EX_TEXT?0xd9:n->kind==MULIB_EX_BYTES?0xc4:0xc7;
                width=n->size<=UINT8_MAX?1:n->size<=UINT16_MAX?2:4;
                st=mulib_ex_bin_head_(w,tag+(width==1?0:width==2?1:2),n->size,width);
                if(!st&&n->kind==MULIB_EX_EXTENSION)st=mulib_ex_bin_head_(w,(unsigned)u,0,0);
            }
        }
        if(st)return st;
        return mulib_ex_bin_emit_(w,n->data,n->size);
    case MULIB_EX_ARRAY:case MULIB_EX_MAP:case MULIB_EX_TAG:
        if(n->kind==MULIB_EX_TAG) {
            if(w->mp)return MULIB_EX_UNSUPPORTED;
            st=mulib_ex_bin_cbor_head_(w,6,u);
        } else {
            count=n->kind==MULIB_EX_MAP?n->children/2:n->children;
            if(w->mp) {
                if(count>UINT32_MAX)return MULIB_EX_UNSUPPORTED;
                tag=n->kind==MULIB_EX_MAP?0x80:0x90;
                if(count<16)st=mulib_ex_bin_head_(w,tag|(unsigned)count,0,0);
                else {tag=n->kind==MULIB_EX_MAP?0xde:0xdc;width=count<=UINT16_MAX?2:4;
                    st=mulib_ex_bin_head_(w,tag+(width==4),count,width);}
            } else st=mulib_ex_bin_cbor_head_(w,n->kind==MULIB_EX_MAP?5:4,count);
        }
        if(st)return st;
        for(j=0;j<n->children;++j){st=mulib_ex_bin_write_node_(w,v,idx);if(st)return st;}
        return MULIB_EX_OK;
    default:return MULIB_EX_UNSUPPORTED;
    }
}
static inline mulib_ex_status mulib_ex_bin_write_(int mp,mulib_ex_view v,const mulib_ex_options *o,unsigned char *p,size_t cap,size_t *n,unsigned *loss)
{
    mulib_ex_bin_out_ w;size_t idx=0;mulib_ex_status st;
    if(!mulib_ex_options_valid(o)||(!p&&cap)||!n||!loss)return MULIB_EX_INVALID;
    st=mulib_ex_validate(v,&o->limits,NULL);if(st)return st;
    w.p=NULL;w.cap=cap<o->limits.max_wire?cap:o->limits.max_wire;w.pos=0;w.loss=0;w.mp=mp;
    st=mulib_ex_bin_write_node_(&w,v,&idx);if(st)return st;
    if(w.loss&~o->allowed_loss)return MULIB_EX_LOSS;
    w.p=p;w.pos=0;idx=0;st=mulib_ex_bin_write_node_(&w,v,&idx);if(st)return st;
    *n=w.pos;*loss=w.loss;return MULIB_EX_OK;
}
static inline mulib_ex_status mulib_ex_cbor_write(void *u,mulib_ex_view v,const mulib_ex_options *o,unsigned char *p,size_t cap,size_t *n,unsigned *loss)
{(void)u;return mulib_ex_bin_write_(0,v,o,p,cap,n,loss);}
static inline mulib_ex_status mulib_ex_msgpack_write(void *u,mulib_ex_view v,const mulib_ex_options *o,unsigned char *p,size_t cap,size_t *n,unsigned *loss)
{(void)u;return mulib_ex_bin_write_(1,v,o,p,cap,n,loss);}
static inline const mulib_ex_codec *mulib_ex_cbor_codec(void)
{
    static const mulib_ex_codec c={MULIB_EX_CODEC_ABI,MULIB_EX_CAP_BINARY|MULIB_EX_CAP_DECODE|MULIB_EX_CAP_ENCODE|MULIB_EX_CAP_ORDERED,
                                  "cbor-native","RFC8949","application/cbor",NULL,mulib_ex_cbor_read,mulib_ex_cbor_write};return &c;
}
static inline const mulib_ex_codec *mulib_ex_msgpack_codec(void)
{
    static const mulib_ex_codec c={MULIB_EX_CODEC_ABI,MULIB_EX_CAP_BINARY|MULIB_EX_CAP_DECODE|MULIB_EX_CAP_ENCODE|MULIB_EX_CAP_ORDERED,
                                  "messagepack-native","MessagePack","application/msgpack",NULL,mulib_ex_msgpack_read,mulib_ex_msgpack_write};return &c;
}
#ifdef __cplusplus
}
#endif
#endif
