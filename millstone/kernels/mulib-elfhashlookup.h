/** @file mulib-elfhashlookup.h
 * @brief Bounded SysV and GNU dynamic symbol hash lookup with candidate filtering.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ELFHASHLOOKUP_H
#define MULIB_ELFHASHLOOKUP_H
#include "mulib-elfhash.h"
#include "mulib-gnuhash.h"
#include "mulib-bincursor.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Candidate callback returns 1 for accepted symbol, 0 to continue, -1
 * for invalid candidate. This supports name, version and binding filtering.
 * Lookups return 1 found, 0 absent, -1 malformed/invalid. Index unchanged
 * unless found. Tables are raw file bytes; symbol count bounds candidates. */
typedef int (*mulib_elfhashlookup_match)(void *,size_t);
static inline uint64_t mulib_elfhashlookup_word(const unsigned char *p,unsigned width,int be)
{
    uint64_t v=0;
    for(unsigned i=0;i<width;++i) v|=(uint64_t)p[be?width-1-i:i]<<(i*8);
    return v;
}
static inline int mulib_elfhashlookup_sysv(const unsigned char *p,size_t n,int be,
    const char *name,size_t symbols,mulib_elfhashlookup_match match,void *user,size_t *index)
{
    size_t buckets,chains,j;
    if(!p||n<8||!name||!match||!index||(be!=0&&be!=1)) return -1;
    buckets=(size_t)mulib_elfhashlookup_word(p,4,be);
    chains=(size_t)mulib_elfhashlookup_word(p+4,4,be);
    if(!buckets||chains!=symbols||buckets>(n-8)/4||chains>(n-8-buckets*4)/4) return -1;
    j=(size_t)mulib_elfhashlookup_word(p+8+4*(mulib_elfhash_hash(name)%buckets),4,be);
    for(size_t step=0;j;++step) {
        int r;
        if(j>=chains||step>=chains) return -1;
        r=match(user,j);
        if(r<0) return -1;
        if(r==1) { *index=j; return 1; }
        j=(size_t)mulib_elfhashlookup_word(p+8+4*(buckets+j),4,be);
    }
    return 0;
}
typedef struct { size_t buckets, first, bloom, bucket_offset, chain_offset; unsigned width, shift; } mulib_elfhashlookup_gnu;
static inline int mulib_elfhashlookup_gnu_open(const unsigned char *p,size_t n,
    unsigned bits,int be,mulib_elfhashlookup_gnu *out)
{
    mulib_elfhashlookup_gnu g;
    if(!p||!out||n<16||(bits!=32&&bits!=64)||(be!=0&&be!=1)) return 0;
    g.buckets=(size_t)mulib_elfhashlookup_word(p,4,be);
    g.first=(size_t)mulib_elfhashlookup_word(p+4,4,be);
    g.bloom=(size_t)mulib_elfhashlookup_word(p+8,4,be);
    g.shift=(unsigned)mulib_elfhashlookup_word(p+12,4,be);
    g.width=bits/8;
    if(!g.buckets||!g.bloom||(g.bloom&(g.bloom-1))||g.shift>=32||
       g.bloom>(n-16)/g.width) return 0;
    g.bucket_offset=16+g.bloom*g.width;
    if(g.buckets>(n-g.bucket_offset)/4) return 0;
    g.chain_offset=g.bucket_offset+g.buckets*4;
    *out=g; return 1;
}
/* Derive dynsym count from the last bucket chain, given bounded raw bytes.
 * Reject invalid bucket indices; empty buckets yield symoffset. */
static inline int mulib_elfhashlookup_gnu_count(const unsigned char *p,size_t n,
    unsigned bits,int be,size_t *count)
{
    mulib_elfhashlookup_gnu g;
    size_t max=0, cap;
    if(!count||!mulib_elfhashlookup_gnu_open(p,n,bits,be,&g)) return 0;
    cap=(n-g.chain_offset)/4;
    for(size_t i=0;i<g.buckets;++i) {
        size_t j=(size_t)mulib_elfhashlookup_word(p+g.bucket_offset+4*i,4,be);
        if(j&&(j<g.first||j-g.first>=cap)) return 0;
        if(j>max) max=j;
    }
    if(!max) { *count=g.first; return 1; }
    for(size_t j=max-g.first;j<cap;++j)
        if(mulib_elfhashlookup_word(p+g.chain_offset+4*j,4,be)&1) {
            if(j>=SIZE_MAX-g.first) return 0;
            *count=g.first+j+1; return 1;
        }
    return 0;
}
static inline int mulib_elfhashlookup_gnu_find(const unsigned char *p,size_t n,
    unsigned bits,int be,const char *name,size_t symbols,
    mulib_elfhashlookup_match match,void *user,size_t *index)
{
    mulib_elfhashlookup_gnu g;
    uint32_t hash;
    uint64_t bloom,mask;
    size_t j,cap;
    if(!name||!match||!index||!mulib_elfhashlookup_gnu_open(p,n,bits,be,&g)||
       g.first>symbols) return -1;
    cap=(n-g.chain_offset)/4;
    if(symbols-g.first>cap) return -1;
    hash=mulib_gnuhash_hash(name);
    bloom=mulib_elfhashlookup_word(p+16+g.width*((hash/bits)&(g.bloom-1)),g.width,be);
    mask=(UINT64_C(1)<<(hash%bits))|(UINT64_C(1)<<((hash>>g.shift)%bits));
    if((bloom&mask)!=mask) return 0;
    j=(size_t)mulib_elfhashlookup_word(p+g.bucket_offset+4*(hash%g.buckets),4,be);
    if(!j) return 0;
    if(j<g.first) return -1;
    for(;j<symbols;++j) {
        uint32_t h=(uint32_t)mulib_elfhashlookup_word(p+g.chain_offset+4*(j-g.first),4,be);
        if((h|1u)==(hash|1u)) {
            int r=match(user,j);
            if(r<0) return -1;
            if(r==1) { *index=j; return 1; }
        }
        if(h&1u) return 0;
    }
    return -1;
}

#ifdef __cplusplus
}
#endif
#endif
