/** @file mulib-exchange-registry.h
 * @brief Versioned codec registry and policy-checked transcode API.
 * C11/C++17; static inline; trusted caller-registered providers only.
 */
#ifndef MULIB_EXCHANGE_REGISTRY_H
#define MULIB_EXCHANGE_REGISTRY_H
#include "mulib-exchange-value.h"
#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_EX_CODEC_ABI 1u
enum {
    MULIB_EX_CAP_TEXT=1u, MULIB_EX_CAP_BINARY=2u, MULIB_EX_CAP_DECODE=4u,
    MULIB_EX_CAP_ENCODE=8u, MULIB_EX_CAP_SCHEMA=16u, MULIB_EX_CAP_ORDERED=32u
};
enum {
    MULIB_EX_LOSS_TYPE=1u, MULIB_EX_LOSS_PRECISION=2u, MULIB_EX_LOSS_ORDER=4u,
    MULIB_EX_LOSS_METADATA=8u, MULIB_EX_LOSS_UNKNOWN=16u, MULIB_EX_LOSS_GRAPH=32u,
    MULIB_EX_LOSS_LEXICAL=64u, MULIB_EX_LOSS_ALL=127u
};
typedef struct mulib_ex_options {
    mulib_ex_limits limits;
    unsigned allowed_loss;
    const void *schema;  /* provider-defined immutable schema; NULL means none */
} mulib_ex_options;
static inline mulib_ex_options mulib_ex_default_options(void)
{
    mulib_ex_options o; o.limits=mulib_ex_default_limits(); o.allowed_loss=0; o.schema=NULL; return o;
}
typedef mulib_ex_status (*mulib_ex_decode_fn)(void *user, const unsigned char *p, size_t n,
    const mulib_ex_options *o, mulib_ex_arena *a, unsigned *loss);
typedef mulib_ex_status (*mulib_ex_encode_fn)(void *user, mulib_ex_view v, const mulib_ex_options *o,
    unsigned char *dst, size_t cap, size_t *written, unsigned *loss);
typedef struct mulib_ex_codec {
    unsigned abi, capabilities;
    const char *id, *version, *media_type;
    void *user;
    mulib_ex_decode_fn decode;
    mulib_ex_encode_fn encode;
} mulib_ex_codec;
typedef struct mulib_ex_registry {
    const mulib_ex_codec **entries;
    size_t count,capacity;
} mulib_ex_registry;
static inline int mulib_ex_codec_valid(const mulib_ex_codec *c)
{
    const unsigned known=MULIB_EX_CAP_TEXT|MULIB_EX_CAP_BINARY|MULIB_EX_CAP_DECODE|MULIB_EX_CAP_ENCODE|
                         MULIB_EX_CAP_SCHEMA|MULIB_EX_CAP_ORDERED;
    return c && c->abi==MULIB_EX_CODEC_ABI && c->id && *c->id && c->version && *c->version &&
        c->media_type && *c->media_type && !(c->capabilities&~known) &&
        ((c->capabilities&MULIB_EX_CAP_TEXT)!=0 || (c->capabilities&MULIB_EX_CAP_BINARY)!=0) &&
        (c->decode!=NULL)==((c->capabilities&MULIB_EX_CAP_DECODE)!=0) &&
        (c->encode!=NULL)==((c->capabilities&MULIB_EX_CAP_ENCODE)!=0) && (c->decode||c->encode);
}
static inline int mulib_ex_registry_valid(const mulib_ex_registry *r)
{ return r && r->count<=r->capacity && (r->entries || !r->capacity); }
static inline const mulib_ex_codec *mulib_ex_find(const mulib_ex_registry *r,const char *id)
{
    size_t i;
    if(!mulib_ex_registry_valid(r)||!id) return NULL;
    for(i=0;i<r->count;++i) if(!strcmp(r->entries[i]->id,id)) return r->entries[i];
    return NULL;
}
static inline mulib_ex_status mulib_ex_register(mulib_ex_registry *r,const mulib_ex_codec *c)
{
    if(!mulib_ex_registry_valid(r)||!mulib_ex_codec_valid(c)||mulib_ex_find(r,c->id)) return MULIB_EX_INVALID;
    if(r->count==r->capacity) return MULIB_EX_LIMIT;
    r->entries[r->count++]=c; return MULIB_EX_OK;
}
static inline mulib_ex_status mulib_ex_unregister(mulib_ex_registry *r,const char *id)
{
    size_t i;
    if(!mulib_ex_registry_valid(r)||!id) return MULIB_EX_INVALID;
    for(i=0;i<r->count;++i) if(!strcmp(r->entries[i]->id,id)) {
        memmove(r->entries+i,r->entries+i+1,(r->count-i-1)*sizeof(*r->entries)); --r->count;
        return MULIB_EX_OK;
    }
    return MULIB_EX_NOT_FOUND;
}
static inline int mulib_ex_options_valid(const mulib_ex_options *o)
{ return o && mulib_ex_limits_valid(&o->limits) && !(o->allowed_loss&~MULIB_EX_LOSS_ALL); }
/* Validate provider-owned result before publishing. Providers must place all
 * nonempty node slices within the appended region of the caller arena. */
static inline mulib_ex_status mulib_ex_decode(const mulib_ex_codec *c,const unsigned char *p,size_t n,
    const mulib_ex_options *o,mulib_ex_arena *a,mulib_ex_view *out,unsigned *loss)
{
    mulib_ex_arena t; mulib_ex_view v; unsigned f=0; size_t j;
    uintptr_t base,ptr; mulib_ex_status st;
    if(!mulib_ex_codec_valid(c)||!mulib_ex_options_valid(o)||!mulib_ex_arena_valid(a)||!out||(!p&&n)) return MULIB_EX_INVALID;
    if(!c->decode || ((c->capabilities&MULIB_EX_CAP_SCHEMA) && !o->schema)) return MULIB_EX_UNSUPPORTED;
    if(n>o->limits.max_wire) return MULIB_EX_LIMIT;
    t=*a; st=c->decode(c->user,p,n,o,&t,&f); if(st) return st;
    if(!mulib_ex_arena_valid(&t)||t.nodes!=a->nodes||t.bytes!=a->bytes||
       t.node_cap!=a->node_cap||t.byte_cap!=a->byte_cap||t.node_count<=a->node_count||t.byte_count<a->byte_count||
       t.node_count-a->node_count>o->limits.max_nodes || t.byte_count-a->byte_count>o->limits.max_bytes)
        return MULIB_EX_PROVIDER;
    if(f&~MULIB_EX_LOSS_ALL) return MULIB_EX_PROVIDER;
    if(f&~o->allowed_loss) return MULIB_EX_LOSS;
    v.nodes=t.nodes+a->node_count; v.count=t.node_count-a->node_count;
    base=(uintptr_t)t.bytes;
    for(j=0;j<v.count;++j) if(v.nodes[j].size) {
        ptr=(uintptr_t)v.nodes[j].data;
        if(!t.bytes||ptr<base||ptr-base<a->byte_count||ptr-base>t.byte_count||
           v.nodes[j].size>t.byte_count-(size_t)(ptr-base)) return MULIB_EX_PROVIDER;
    }
    st=mulib_ex_validate(v,&o->limits,NULL); if(st) return st;
    *a=t; *out=v; if(loss) *loss=f; return MULIB_EX_OK;
}
/* Generic encoder receives a scratch destination. Failed providers may alter
 * scratch bytes but must not publish a count. No user-visible destination
 * writes occur until transcode completes. Direct users must stage if needed. */
static inline mulib_ex_status mulib_ex_encode(const mulib_ex_codec *c,mulib_ex_view v,
    const mulib_ex_options *o,unsigned char *dst,size_t cap,size_t *written,unsigned *loss)
{
    unsigned f=0; size_t n=0; mulib_ex_status st;
    if(!mulib_ex_codec_valid(c)||!mulib_ex_options_valid(o)||!written||(!dst&&cap)) return MULIB_EX_INVALID;
    if(!c->encode||((c->capabilities&MULIB_EX_CAP_SCHEMA)&&!o->schema)) return MULIB_EX_UNSUPPORTED;
    st=mulib_ex_validate(v,&o->limits,NULL); if(st) return st;
    if(cap>o->limits.max_wire) cap=o->limits.max_wire;
    st=c->encode(c->user,v,o,dst,cap,&n,&f); if(st) return st;
    if(n>cap || (f&~MULIB_EX_LOSS_ALL)) return MULIB_EX_PROVIDER;
    if(f&~o->allowed_loss) return MULIB_EX_LOSS;
    *written=n; if(loss) *loss=f; return MULIB_EX_OK;
}
/* Cross-format transaction: scratch and arena storage must not overlap input
 * or final output. Caller arena counts remain unchanged on either outcome
 * (temporary decoded view is not returned), output and report commit together. */
static inline mulib_ex_status mulib_ex_transcode(const mulib_ex_codec *source,const mulib_ex_codec *target,
    const unsigned char *p,size_t n,const mulib_ex_options *read_opts,const mulib_ex_options *write_opts,
    const mulib_ex_arena *workspace,unsigned char *scratch,size_t scratch_cap,
    unsigned char *dst,size_t cap,size_t *written,unsigned *loss)
{
    mulib_ex_arena a; mulib_ex_view v; unsigned fl=0,fr=0; size_t len; mulib_ex_status st;
    if(!mulib_ex_arena_valid(workspace)||!written||(!scratch&&scratch_cap)||(!dst&&cap)) return MULIB_EX_INVALID;
    a=*workspace;
    st=mulib_ex_decode(source,p,n,read_opts,&a,&v,&fl); if(st) return st;
    st=mulib_ex_encode(target,v,write_opts,scratch,scratch_cap,&len,&fr); if(st) return st;
    if(len>cap) return MULIB_EX_LIMIT;
    if(len) memmove(dst,scratch,len);
    *written=len; if(loss) *loss=fl|fr; return MULIB_EX_OK;
}
#ifdef __cplusplus
}
#endif
#endif
