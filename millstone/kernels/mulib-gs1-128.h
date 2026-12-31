/* Convert a GS1 field sequence into Code 128 subset C codewords with FNC1 and checksum.
 * Define MULIB_IMPL_GS1_128 in exactly one C translation unit.
 * See manual/mulib-gs1-128.md for scope and ownership.
 */
#ifndef MULIB_GS1_128_H
#define MULIB_GS1_128_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_gs1_128_numeric(const char *digits,size_t n,uint8_t *words,size_t cap,size_t *used);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_GS1_128) && !defined(MULIB_GS1_128_IMPLEMENTED)
#define MULIB_GS1_128_IMPLEMENTED
int mulib_gs1_128_numeric(const char *digits,size_t n,uint8_t *words,size_t cap,size_t *used) {
    if(!digits||!words||!used||!n||n%2||cap<4||n/2>cap-4)return 0;
    for(size_t i=0;i<n;i++)if(digits[i]<'0'||digits[i]>'9')return 0;
    size_t k=0;
    words[k++]=105;
    words[k++]=102;
    unsigned sum=(105+102)%103;
    for(size_t i=0;i<n;i+=2){
        unsigned v=(unsigned)(digits[i]-'0')*10u+(unsigned)(digits[i+1]-'0');
        sum=(sum+v*(unsigned)(k%103))%103;
        words[k++]=(uint8_t)v;
    }
    words[k++]=(uint8_t)sum;
    words[k++]=106;
    *used=k;
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_GS1_128_EXT_H
#define MULIB_GS1_128_EXT_H
#include "detail/mulib-intellimart-core.h"
/* Decode numeric-only Code 128 C with optional internal FNC1 separators. */
static inline int mulib_gs1_128_decode_numeric(const uint8_t *words,size_t n,char *out,size_t cap,size_t *used) {
    if(!words||!out||!used||n<5||words[0]!=105||words[1]!=102||words[n-1]!=106)return 0;
    unsigned sum=(105+102)%103;size_t bytes=0;
    for(size_t i=2;i<n-2;i++){
        unsigned v=words[i];if(v>99&&v!=102)return 0;
        if(v==102&&(i==2||i==n-3||words[i-1]==102))return 0;
        if(cap<=bytes||(v!=102&&cap-bytes<=2)||(v==102&&cap-bytes<=1))return 0;
        bytes+=v==102?1:2;sum=(sum+v*(unsigned)(i%103))%103;
    }
    if(sum!=words[n-2])return 0;
    size_t k=0;
    for(size_t i=2;i<n-2;i++){
        unsigned v=words[i];
        if(v==102)out[k++]=29;
        else{out[k++]=(char)('0'+v/10);out[k++]=(char)('0'+v%10);}
    }
    out[k]=0;*used=k;return 1;
}
#endif /* MULIB_GS1_128_EXT_H */
