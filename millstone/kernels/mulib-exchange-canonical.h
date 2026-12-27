/** @file mulib-exchange-canonical.h
 * @brief Deterministic ordered typed-tape fingerprint and canonical byte emitter.
 * Internal identity profile, not RFC 8785, ASN.1 DER, or deterministic CBOR.
 * Static inline C11/C++17; SHA-256 needs MULIB_IMPL_SHA; validation needs MULIB_IMPL_UTF8.
 */
#ifndef MULIB_EXCHANGE_CANONICAL_H
#define MULIB_EXCHANGE_CANONICAL_H
#include "mulib-exchange-value.h"
#include "mulib-sha.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_ex_canonical_sink)(void *user,const unsigned char *bytes,size_t n);
static inline void mulib_ex_canonical_u64_(unsigned char *p,uint64_t v)
{ unsigned j;for(j=0;j<8;++j)p[j]=(unsigned char)(v>>(56-8*j)); }
/* Length-prefixed domain marker, count, then type+child count+payload length+
 * numeric members+payload. Ordered representations preserve map duplicates,
 * graph reference IDs, float bit patterns, and exact decimal spelling. */
static inline mulib_ex_status mulib_ex_canonical_emit(mulib_ex_view v,const mulib_ex_limits *l,
    mulib_ex_canonical_sink sink,void *user)
{
    static const unsigned char marker[]="MuLIB/Exchange/Ordered/1";
    unsigned char b[37]; size_t j,total=sizeof marker+8; mulib_ex_status st;
    if(!sink)return MULIB_EX_INVALID;
    st=mulib_ex_validate(v,l,NULL);if(st)return st;
    if(total>l->max_wire)return MULIB_EX_LIMIT;
    for(j=0;j<v.count;++j) {
        if(sizeof b>l->max_wire-total||v.nodes[j].size>l->max_wire-total-sizeof b)return MULIB_EX_LIMIT;
        total+=sizeof b+v.nodes[j].size;
    }
    if(!sink(user,marker,sizeof marker))return MULIB_EX_PROVIDER;
    mulib_ex_canonical_u64_(b,(uint64_t)v.count);if(!sink(user,b,8))return MULIB_EX_PROVIDER;
    for(j=0;j<v.count;++j) {
        const mulib_ex_node *n=v.nodes+j;unsigned k;
        b[0]=(unsigned char)n->kind;
        mulib_ex_canonical_u64_(b+1,(uint64_t)n->children);
        mulib_ex_canonical_u64_(b+9,(uint64_t)n->size);
        mulib_ex_canonical_u64_(b+17,n->u);
        mulib_ex_canonical_u64_(b+25,(uint64_t)n->i);
        for(k=0;k<4;++k)b[33+k]=(unsigned char)((uint32_t)n->aux>>(24-8*k));
        if(!sink(user,b,sizeof b)||(n->size&&!sink(user,n->data,n->size)))return MULIB_EX_PROVIDER;
    }
    return MULIB_EX_OK;
}
static inline int mulib_ex_canonical_hash_sink_(void *u,const unsigned char *p,size_t n)
{ return mulib_sha_update((mulib_sha_ctx *)u,p,n); }
/* Hash is an identity/integrity primitive, not authentication. */
static inline mulib_ex_status mulib_ex_fingerprint(mulib_ex_view v,const mulib_ex_limits *l,unsigned char out[32])
{
    mulib_sha_ctx sha;unsigned char result[32];mulib_ex_status st;
    if(!out)return MULIB_EX_INVALID;
    if(!mulib_sha_init(&sha,MULIB_SHA256))return MULIB_EX_PROVIDER;
    st=mulib_ex_canonical_emit(v,l,mulib_ex_canonical_hash_sink_,&sha);if(st)return st;
    if(!mulib_sha_final(&sha,result,sizeof result))return MULIB_EX_PROVIDER;
    memcpy(out,result,sizeof result);return MULIB_EX_OK;
}
#ifdef __cplusplus
}
#endif
#endif
