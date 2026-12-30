/* Parse the workbook's fictional sequence, grams, stability, unit line protocol.
 * Define MULIB_IMPL_WEIGHSCALE in exactly one C translation unit.
 * See manual/mulib-weighscale.md for scope and ownership.
 */
#ifndef MULIB_WEIGHSCALE_H
#define MULIB_WEIGHSCALE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t seq;uint32_t grams;int stable;} mulib_weighscale_sample;
int mulib_weighscale_parse(const char *s,size_t n,mulib_weighscale_sample *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_WEIGHSCALE) && !defined(MULIB_WEIGHSCALE_IMPLEMENTED)
#define MULIB_WEIGHSCALE_IMPLEMENTED
int mulib_weighscale_parse(const char *s,size_t n,mulib_weighscale_sample *out){
    if(!s||!out||n>64||n<7)return 0;
    size_t i=0;
    uint64_t v[2]={
    0,0}
    ;
    for(int f=0;f<2;f++){
        size_t j=i;
        while(i<n&&s[i]>='0'&&s[i]<='9'){
            unsigned d=(unsigned)(s[i++]-'0');
            if(v[f]>(UINT64_MAX-d)/10)return 0;
            v[f]=v[f]*10+d;
        }
        if(i==j||i==n||s[i++]!=',')return 0;
    }
    if(!v[0]||v[1]>UINT32_MAX)return 0;
    size_t left=n-i;
    int stable;
    if(left==8&&!memcmp(s+i,"stable,g",8))stable=1;
    else if(left==8&&!memcmp(s+i,"moving,g",8))stable=0;
    else return 0;
    *out=(mulib_weighscale_sample){
    v[0],(uint32_t)v[1],stable}
    ;
    return 1;
}
#endif
