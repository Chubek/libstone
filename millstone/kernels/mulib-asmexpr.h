/** @file mulib-asmexpr.h
 * @brief Parse checked integer literals and affine symbol plus addend expressions.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ASMEXPR_H
#define MULIB_ASMEXPR_H
#include <limits.h>
#include "mulib-asmlex.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { size_t symbol_offset, symbol_size; int64_t addend; } mulib_asmexpr;
/* Decimal, 0x hex, 0b binary, 0o octal. Entire token must be numeric. */
static inline int mulib_asmexpr_uint(const char *s, size_t n, uint64_t limit, uint64_t *out)
{
    size_t i=0;
    unsigned base=10;
    uint64_t v=0;
    if (!s || !n || !out) return 0;
    if (n>=2 && s[0]=='0') {
        if (s[1]=='x'||s[1]=='X') base=16;
        else if (s[1]=='b'||s[1]=='B') base=2;
        else if (s[1]=='o'||s[1]=='O') base=8;
        if (base!=10) i=2;
    }
    if (i==n) return 0;
    for (;i<n;++i) {
        unsigned char c=(unsigned char)s[i];
        unsigned d=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:255;
        if (d>=base || d>limit || v>(limit-d)/base) return 0;
        v=v*base+d;
    }
    *out=v; return 1;
}
/* Grammar: [+-] integer | name [ ('+'|'-') integer ]. Entire span consumed.
 * Symbol offset/size borrow the original expression; zero size is constant. */
static inline int mulib_asmexpr_parse(const char *s,size_t n,mulib_asmexpr *out)
{
    mulib_asmlex l={s,n,0,0};
    mulib_asmlex_token t;
    mulib_asmexpr e={0,0,0};
    uint64_t v;
    int negative=0;
    if (!out || !s) return 0;
    mulib_asmlex_next(&l,&t);
    if (t.kind==MULIB_ASMLEX_NAME) {
        e.symbol_offset=t.offset; e.symbol_size=t.size;
        if (mulib_asmlex_next(&l,&t)==MULIB_ASMLEX_END) { *out=e; return 1; }
        if (t.kind!=MULIB_ASMLEX_PUNCT || (s[t.offset]!='+' && s[t.offset]!='-')) return 0;
    }
    if (t.kind==MULIB_ASMLEX_PUNCT && (s[t.offset]=='+' || s[t.offset]=='-')) {
        negative=s[t.offset]=='-';
        mulib_asmlex_next(&l,&t);
    }
    if (t.kind!=MULIB_ASMLEX_NUMBER ||
        !mulib_asmexpr_uint(s+t.offset,t.size,(uint64_t)INT64_MAX+(unsigned)negative,&v) ||
        mulib_asmlex_next(&l,&t)!=MULIB_ASMLEX_END) return 0;
    e.addend=negative?(v==(uint64_t)INT64_MAX+1?INT64_MIN:-(int64_t)v):(int64_t)v;
    *out=e; return 1;
}

#ifdef __cplusplus
}
#endif
#endif
