
/** @file mulib-leb128.h
 * @brief Unsigned and signed LEB128.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LEB128_H
#define MULIB_LEB128_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline size_t mulib_leb128_encode(uint64_t v,unsigned char *p){if(!p)return 0;size_t n=0;do{unsigned x=v&127;v>>=7;p[n++]=(unsigned char)(x|(v?128:0));}while(v);return n;}
static inline int mulib_leb128_decode(const unsigned char *p,size_t n,uint64_t *r,size_t *used){if(!p||!r||!used)return 0;uint64_t v=0;for(size_t i=0;i<10&&i<n;i++){unsigned x=p[i];if(i==9&&(x&126))return 0;v|=(uint64_t)(x&127)<<(7*i);if(!(x&128)){*r=v;*used=i+1;return 1;}}return 0;}
static inline int mulib_leb128_signed(const unsigned char *p,size_t n,int64_t *r,size_t *used){if(!p||!r||!used)return 0;uint64_t v=0;for(size_t i=0;i<10&&i<n;i++){unsigned x=p[i];if(i==9&&x!=0&&x!=127)return 0;v|=(uint64_t)(x&127)<<(7*i);if(!(x&128)){if(i<9&&(x&64))v|=UINT64_MAX<<(7*(i+1));*r=v<=INT64_MAX?(int64_t)v:-1-(int64_t)~v;*used=i+1;return 1;}}return 0;}
#ifdef __cplusplus
}
#endif
#endif
