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

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_EPC_EXT_H
#define MULIB_EPC_EXT_H
#include "detail/mulib-intellimart-core.h"
/* SGTIN-96 binary fields. Partition determines decimal field widths. */
typedef struct {uint8_t filter,partition;uint64_t company,item,serial;} mulib_epc_sgtin96;
static inline int mulib_epc_sgtin96_valid(mulib_epc_sgtin96 v) {
    static const uint64_t company_limit[]={UINT64_C(1000000000000),UINT64_C(100000000000),UINT64_C(10000000000),UINT64_C(1000000000),UINT64_C(100000000),UINT64_C(10000000),UINT64_C(1000000)};
    static const uint32_t item_limit[]={10,100,1000,10000,100000,1000000,10000000};
    return v.filter<8&&v.partition<7&&v.company<company_limit[v.partition]&&v.item<item_limit[v.partition]&&v.serial<(UINT64_C(1)<<38);
}
static inline int mulib_epc_sgtin96_encode(mulib_epc_sgtin96 v,uint8_t out[12]) {
    static const unsigned bits[]={40,37,34,30,27,24,20};
    if(!out||!mulib_epc_sgtin96_valid(v))return 0;
    uint64_t product=(v.company<<(44-bits[v.partition]))|v.item;
    out[0]=0x30;out[1]=(uint8_t)((v.filter<<5)|(v.partition<<2)|(product>>42));
    for(unsigned i=0;i<5;i++)out[2+i]=(uint8_t)(product>>(34-8*i));
    out[7]=(uint8_t)((product<<6)|(v.serial>>32));
    for(unsigned i=0;i<4;i++)out[8+i]=(uint8_t)(v.serial>>(24-8*i));
    return 1;
}
static inline int mulib_epc_sgtin96_decode(const uint8_t p[12],mulib_epc_sgtin96 *out) {
    static const unsigned bits[]={40,37,34,30,27,24,20};
    if(!p||!out||p[0]!=0x30)return 0;
    mulib_epc_sgtin96 v;
    v.filter=p[1]>>5;v.partition=(p[1]>>2)&7;if(v.partition==7)return 0;
    uint64_t product=p[1]&3;
    for(unsigned i=2;i<7;i++)product=(product<<8)|p[i];
    product=(product<<2)|(p[7]>>6);
    unsigned ib=44-bits[v.partition];v.company=product>>ib;v.item=product&((UINT64_C(1)<<ib)-1);
    v.serial=p[7]&63;for(unsigned i=8;i<12;i++)v.serial=(v.serial<<8)|p[i];
    if(!mulib_epc_sgtin96_valid(v))return 0;
    *out=v;return 1;
}
#endif /* MULIB_EPC_EXT_H */
