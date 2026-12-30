/* Encode and decode hexadecimal EPC byte sequences.
 * Define MULIB_IMPL_EPC in exactly one C translation unit.
 * See manual/mulib-epc.md for scope and ownership.
 */
#ifndef MULIB_EPC_H
#define MULIB_EPC_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_epc_decode(const char *s,size_t n,uint8_t *out,size_t cap,size_t *used);
int mulib_epc_encode(const uint8_t *s,size_t n,char *out,size_t cap);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_EPC) && !defined(MULIB_EPC_IMPLEMENTED)
#define MULIB_EPC_IMPLEMENTED
int mulib_epc_decode(const char *s,size_t n,uint8_t *out,size_t cap,size_t *used) {
    if(!s||!out||!used||!n||n%2||n/2>cap)return 0;
    for(size_t i=0;i<n;i++){
        unsigned c=(unsigned char)s[i],v;
        if(c>='0'&&c<='9')v=c-'0';
        else if(c>='a'&&c<='f')v=c-'a'+10;
        else if(c>='A'&&c<='F')v=c-'A'+10;
        else return 0;
        if(i%2)out[i/2]|=(uint8_t)v;
        else out[i/2]=(uint8_t)(v<<4);
    }
    *used=n/2;
    return 1;
}
int mulib_epc_encode(const uint8_t *s,size_t n,char *out,size_t cap) {
    if(!s||!out||!n||cap==0||n>(cap-1)/2)return 0;
    const char hex[]="0123456789ABCDEF";
    for(size_t i=0;i<n;i++){
        out[i*2]=hex[s[i]>>4];
        out[i*2+1]=hex[s[i]&15];
    }
    out[2*n]=0;
    return 1;
}
#endif
