/* ECC 200 ASCII codeword generation for the 10x10 symbol (3 data and 5 parity words).
 * Define MULIB_IMPL_DATAMATRIX in exactly one C translation unit.
 * See manual/mulib-datamatrix.md for scope and ownership.
 */
#ifndef MULIB_DATAMATRIX_H
#define MULIB_DATAMATRIX_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_datamatrix_codewords(const uint8_t *text,size_t n,uint8_t out[8]);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_DATAMATRIX) && !defined(MULIB_DATAMATRIX_IMPLEMENTED)
#define MULIB_DATAMATRIX_IMPLEMENTED
int mulib_datamatrix_codewords(const uint8_t *text,size_t n,uint8_t out[8]) {
    if(!text||!out||!n||n>6)return 0;
    uint8_t data[3]={
    0}
    ;
    size_t k=0;
    for(size_t i=0;i<n;){
        if(k==3)return 0;
        uint8_t v=text[i++];
        if(v>127)return 0;
        if(v>='0'&&v<='9'&&i<n&&text[i]>='0'&&text[i]<='9'){
            data[k++]=(uint8_t)(130+10*(v-'0')+text[i++]-'0');
        }
        else data[k++]=(uint8_t)(v+1);
    }
    if(k<3)data[k++]=129;
    while(k<3){
        unsigned r=((149*(k+1))%253)+1,v=129+r;
        data[k++]=(uint8_t)(v>254?v-254:v);
    }
    /* GF(256), primitive polynomial 0x12d, generator roots alpha^1..alpha^5. */
    uint8_t exp[510],log[256]={
    0}
    ,g[6]={
    1,0,0,0,0,0}
    ;
    unsigned x=1;
    for(unsigned i=0;i<255;i++){
        exp[i]=(uint8_t)x;
        log[x]=(uint8_t)i;
        x<<=1;
        if(x&256)x^=0x12d;
    }
    for(unsigned i=255;i<510;i++)exp[i]=exp[i-255];
    for(unsigned r=1;r<=5;r++)for(unsigned j=r;j>0;j--){
        uint8_t v=g[j-1];
        g[j]^=v?exp[(unsigned)log[v]+r]:0;
    }
    uint8_t rem[8]={
    0}
    ;
    memcpy(rem,data,3);
    for(unsigned i=0;i<3;i++){
        uint8_t v=rem[i];
        if(v)for(unsigned j=0;j<=5;j++)if(g[j])rem[i+j]^=exp[(unsigned)log[v]+log[g[j]]];
    }
    memcpy(out,data,3);
    memcpy(out+3,rem+3,5);
    return 1;
}
#endif
