/* Internal shared checked arithmetic and endian helpers. */
#ifndef MULIB_INTELLIMART_CORE_H
#define MULIB_INTELLIMART_CORE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>
static inline int mulib_im_add(uint64_t a,uint64_t b,uint64_t *v) {
    if (b>UINT64_MAX-a) return 0;
    *v=a+b; return 1;
}
static inline int mulib_im_mul(uint64_t a,uint64_t b,uint64_t *v) {
    if (a && b>UINT64_MAX/a) return 0;
    *v=a*b; return 1;
}
static inline int mulib_im_delta(uint64_t expected,uint64_t observed,int64_t *v) {
    uint64_t d=expected>observed?expected-observed:observed-expected;
    if (expected>observed) {
        if (d>UINT64_C(1)+INT64_MAX) return 0;
        *v=d==UINT64_C(1)+INT64_MAX?INT64_MIN:-(int64_t)d;
    } else {
        if (d>INT64_MAX) return 0;
        *v=(int64_t)d;
    }
    return 1;
}
static inline void mulib_im_put(uint8_t *p,uint64_t v,size_t n) {
    for (size_t i=0;i<n;i++) {p[i]=(uint8_t)v;v>>=8;}
}
static inline uint64_t mulib_im_get(const uint8_t *p,size_t n) {
    uint64_t v=0; while(n) {--n;v=(v<<8)|p[n];} return v;
}
static inline uint32_t mulib_im_crc(const uint8_t *p,size_t n) {
    uint32_t c=UINT32_MAX;
    for(size_t i=0;i<n;i++) {c^=p[i];for(unsigned j=0;j<8;j++) c=(c>>1)^((0u-(c&1u))&0xedb88320u);}
    return ~c;
}
#endif
