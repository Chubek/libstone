/** @file mulib-exchange-value.h
 * @brief Typed, bounded, ordered data exchange event tape. No JSON-shaped restrictions.
 * Static inline C11/C++17. UTF-8 validation needs MULIB_IMPL_UTF8 in one TU.
 */
#ifndef MULIB_EXCHANGE_VALUE_H
#define MULIB_EXCHANGE_VALUE_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "mulib-utf8.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum mulib_ex_status {
    MULIB_EX_OK=0, MULIB_EX_INVALID=-1, MULIB_EX_SYNTAX=-2, MULIB_EX_LIMIT=-3,
    MULIB_EX_UNSUPPORTED=-4, MULIB_EX_LOSS=-5, MULIB_EX_PROVIDER=-6,
    MULIB_EX_NOT_FOUND=-7
} mulib_ex_status;
typedef enum mulib_ex_kind {
    MULIB_EX_NULL=0, MULIB_EX_MISSING, MULIB_EX_BOOL, MULIB_EX_I64, MULIB_EX_U64,
    MULIB_EX_F64_BITS, MULIB_EX_NUMBER, MULIB_EX_TEXT, MULIB_EX_BYTES,
    MULIB_EX_DECIMAL, MULIB_EX_TIMESTAMP, MULIB_EX_UUID,
    MULIB_EX_ARRAY, MULIB_EX_MAP, MULIB_EX_RECORD, MULIB_EX_FIELD,
    MULIB_EX_TAG, MULIB_EX_ANCHOR, MULIB_EX_REFERENCE,
    MULIB_EX_ELEMENT, MULIB_EX_ATTRIBUTE, MULIB_EX_TABLE, MULIB_EX_ROW,
    MULIB_EX_F16_BITS, MULIB_EX_F32_BITS, MULIB_EX_NEGINT, MULIB_EX_SIMPLE, MULIB_EX_EXTENSION
} mulib_ex_kind;
typedef struct mulib_ex_node {
    mulib_ex_kind kind;
    size_t children;                 /* immediate children in preorder */
    const unsigned char *data;        /* length-delimited string, number, name, or bytes */
    size_t size;
    uint64_t u;                      /* bool, unsigned, IEEE bits, tag/id, table width */
    int64_t i;                       /* signed integer, coefficient, Unix seconds */
    int32_t aux;                      /* decimal exponent or nanoseconds */
} mulib_ex_node;
typedef struct mulib_ex_view { const mulib_ex_node *nodes; size_t count; } mulib_ex_view;
typedef struct mulib_ex_limits {
    size_t max_nodes, max_bytes, max_depth, max_work, max_wire;
} mulib_ex_limits;
#define MULIB_EX_MAX_DEPTH 128u
static inline mulib_ex_limits mulib_ex_default_limits(void)
{
    mulib_ex_limits lim;
    lim.max_nodes=65536; lim.max_bytes=16u*1024u*1024u; lim.max_depth=64;
    lim.max_work=4u*1024u*1024u; lim.max_wire=32u*1024u*1024u; return lim;
}
static inline int mulib_ex_limits_valid(const mulib_ex_limits *l)
{ return l && l->max_nodes && l->max_depth && l->max_depth<=MULIB_EX_MAX_DEPTH && l->max_work; }
static inline int mulib_ex_digit(unsigned char c) { return c>='0' && c<='9'; }
/* JSON/RFC 8259 numeric lexeme; preserves arbitrary precision, exponent spelling and -0. */
static inline int mulib_ex_number_valid(const unsigned char *p, size_t n)
{
    size_t i=0;
    if(!p || !n) return 0;
    if(p[i]=='-') {if(++i==n) return 0;}
    if(p[i]=='0') ++i;
    else {
        if(p[i]<'1' || p[i]>'9') return 0;
        do {++i;} while(i<n && mulib_ex_digit(p[i]));
    }
    if(i<n && p[i]=='.') {
        if(++i==n || !mulib_ex_digit(p[i])) return 0;
        do {++i;} while(i<n && mulib_ex_digit(p[i]));
    }
    if(i<n && (p[i]=='e'||p[i]=='E')) {
        if(++i==n) return 0;
        if(p[i]=='+'||p[i]=='-') {if(++i==n) return 0;}
        if(!mulib_ex_digit(p[i])) return 0;
        do {++i;} while(i<n && mulib_ex_digit(p[i]));
    }
    return i==n;
}
static inline int mulib_ex_text_kind(mulib_ex_kind k)
{
    return k==MULIB_EX_TEXT || k==MULIB_EX_FIELD || k==MULIB_EX_ELEMENT || k==MULIB_EX_ATTRIBUTE;
}
static inline int mulib_ex_meta_kind(mulib_ex_kind k)
{ return k==MULIB_EX_FIELD || k==MULIB_EX_ATTRIBUTE || k==MULIB_EX_ROW; }
/* Shape and payload checks. Unused payload fields must be zero; prevents ambiguous hashing. */
static inline int mulib_ex_node_valid(const mulib_ex_node *n)
{
    int bytes=0, uses_u=0, uses_i=0, uses_aux=0, container=0;
    if(!n || (!n->data && n->size)) return 0;
    switch(n->kind) {
    case MULIB_EX_NULL: case MULIB_EX_MISSING: break;
    case MULIB_EX_BOOL: if(n->u>1) return 0; uses_u=1; break;
    case MULIB_EX_F64_BITS: case MULIB_EX_U64: uses_u=1; break;
    case MULIB_EX_F16_BITS: if(n->u>UINT16_MAX) return 0; uses_u=1; break;
    case MULIB_EX_F32_BITS: if(n->u>UINT32_MAX) return 0; uses_u=1; break;
    case MULIB_EX_NEGINT: if(n->u<=INT64_MAX) return 0; uses_u=1; break; /* mathematical -1-u */
    case MULIB_EX_SIMPLE: if(n->u>255 || (n->u>=20 && n->u<=22) || (n->u>=24 && n->u<32)) return 0; uses_u=1; break;
    case MULIB_EX_EXTENSION: if(n->u>255) return 0; uses_u=bytes=1; break;
    case MULIB_EX_I64: uses_i=1; break;
    case MULIB_EX_NUMBER: if(!mulib_ex_number_valid(n->data,n->size)) return 0; bytes=1; break;
    case MULIB_EX_TEXT: case MULIB_EX_BYTES: bytes=1; break;
    case MULIB_EX_UUID: if(n->size!=16) return 0; bytes=1; break;
    case MULIB_EX_DECIMAL: uses_i=uses_aux=1; break;
    case MULIB_EX_TIMESTAMP: if(n->aux<0 || n->aux>=1000000000) return 0; uses_i=uses_aux=1; break;
    case MULIB_EX_ARRAY: case MULIB_EX_RECORD: case MULIB_EX_ROW: container=1; break;
    case MULIB_EX_MAP: if(n->children%2) return 0; container=1; break;
    case MULIB_EX_FIELD: if(n->children!=1 || (!n->u && !n->size)) return 0; container=bytes=uses_u=1; break;
    case MULIB_EX_TAG: case MULIB_EX_ANCHOR:
        if(n->children!=1 || (n->kind==MULIB_EX_ANCHOR && !n->u)) return 0;
        container=uses_u=1; break;
    case MULIB_EX_REFERENCE: if(!n->u) return 0; uses_u=1; break;
    case MULIB_EX_ELEMENT: if(!n->size) return 0; container=bytes=1; break;
    case MULIB_EX_ATTRIBUTE: if(!n->size || n->children!=1) return 0; container=bytes=1; break;
    case MULIB_EX_TABLE: uses_u=container=1; break;
    default: return 0;
    }
    if((!bytes && (n->size || n->data)) || (!uses_u && n->u) || (!uses_i && n->i) ||
       (!uses_aux && n->aux) || (!container && n->children)) return 0;
    return !mulib_ex_text_kind(n->kind) || !n->size || mulib_utf8_validate(n->data,n->size);
}
/* Ordered tape validation, including symbolic references and bounded graph work.
 * Does not enforce semantic schema, NCName, uniqueness of map keys, or HTML rules. */
static inline mulib_ex_status mulib_ex_validate(mulib_ex_view v, const mulib_ex_limits *l, size_t *bad)
{
    struct frame { const mulib_ex_node *parent; size_t left; int contents; } st[MULIB_EX_MAX_DEPTH];
    size_t depth=0,bytes=0,work=0,j,k; const mulib_ex_node *n;
    if(!mulib_ex_limits_valid(l) || !v.nodes || !v.count) return MULIB_EX_INVALID;
    if(v.count>l->max_nodes) return MULIB_EX_LIMIT;
    for(j=0;j<v.count;++j) {
        n=v.nodes+j;
        while(depth && !st[depth-1].left) --depth;
        if((j && !depth) || (!j && mulib_ex_meta_kind(n->kind))) goto invalid;
        if(depth>=l->max_depth || n->size>l->max_bytes-bytes ||
           work==l->max_work || n->size>l->max_work-work-1) goto limit;
        bytes+=n->size; work+=n->size+1;
        if(!mulib_ex_node_valid(n) || n->children>v.count-j-1) goto invalid;
        if(depth) {
            struct frame *f=&st[depth-1];
            switch(f->parent->kind) {
            case MULIB_EX_RECORD: if(n->kind!=MULIB_EX_FIELD) goto invalid; break;
            case MULIB_EX_TABLE: if(n->kind!=MULIB_EX_ROW || n->children!=f->parent->u) goto invalid; break;
            case MULIB_EX_ELEMENT:
                if(n->kind==MULIB_EX_ATTRIBUTE) {if(f->contents) goto invalid;}
                else {if(mulib_ex_meta_kind(n->kind)) goto invalid; f->contents=1;}
                break;
            case MULIB_EX_ATTRIBUTE: if(n->kind!=MULIB_EX_TEXT) goto invalid; break;
            default: if(mulib_ex_meta_kind(n->kind)) goto invalid; break;
            }
            --f->left;
        }
        if(n->children) {
            if(depth==MULIB_EX_MAX_DEPTH) goto limit;
            st[depth].parent=n; st[depth].left=n->children; st[depth].contents=0; ++depth;
        }
        if(n->kind==MULIB_EX_ANCHOR || n->kind==MULIB_EX_REFERENCE) {
            int found=0;
            for(k=0;k<v.count;++k) {
                if(work==l->max_work) goto limit;
                ++work;
                if(v.nodes[k].kind==MULIB_EX_ANCHOR && v.nodes[k].u==n->u) {
                    if(found) goto invalid;
                    found=1;
                }
            }
            if(!found) goto invalid;
        }
    }
    while(depth && !st[depth-1].left) --depth;
    if(depth) goto invalid;
    return MULIB_EX_OK;
invalid:
    if(bad) *bad=j;
    return MULIB_EX_INVALID;
limit:
    if(bad) *bad=j;
    return MULIB_EX_LIMIT;
}
/* Return the exclusive end of the subtree at index; no unbounded recursion.
 * Use after document validation. Failure leaves out unchanged. */
static inline mulib_ex_status mulib_ex_subtree(mulib_ex_view v,size_t index,size_t *out)
{
    size_t left=1,j;
    if(!v.nodes || index>=v.count || !out) return MULIB_EX_INVALID;
    for(j=index;j<v.count;++j) {
        --left;
        if(left>v.count-j-1 || v.nodes[j].children>v.count-j-1-left) return MULIB_EX_INVALID;
        left+=v.nodes[j].children;
        if(!left) {*out=j+1; return MULIB_EX_OK;}
    }
    return MULIB_EX_INVALID;
}
/* Caller-owned arena; pointers remain stable. All counts committed only on success. */
typedef struct mulib_ex_arena {
    mulib_ex_node *nodes; size_t node_cap,node_count;
    unsigned char *bytes; size_t byte_cap,byte_count;
} mulib_ex_arena;
static inline int mulib_ex_arena_valid(const mulib_ex_arena *a)
{
    return a && a->node_count<=a->node_cap && a->byte_count<=a->byte_cap &&
           (a->nodes || !a->node_cap) && (a->bytes || !a->byte_cap);
}
static inline mulib_ex_status mulib_ex_push(mulib_ex_arena *a, mulib_ex_node n)
{
    if(!mulib_ex_arena_valid(a) || (!n.data && n.size)) return MULIB_EX_INVALID;
    if(a->node_count==a->node_cap || n.size>a->byte_cap-a->byte_count) return MULIB_EX_LIMIT;
    if(n.size) {memmove(a->bytes+a->byte_count,n.data,n.size); n.data=a->bytes+a->byte_count;}
    else n.data=NULL;
    a->nodes[a->node_count++]=n; a->byte_count+=n.size; return MULIB_EX_OK;
}
#ifdef __cplusplus
}
#endif
#endif
