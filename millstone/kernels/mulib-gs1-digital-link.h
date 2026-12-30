/* Extract the GTIN segment from a restricted HTTPS Digital Link URI.
 * Define MULIB_IMPL_GS1_DIGITAL_LINK in exactly one C translation unit.
 * See manual/mulib-gs1-digital-link.md for scope and ownership.
 */
#ifndef MULIB_GS1_DIGITAL_LINK_H
#define MULIB_GS1_DIGITAL_LINK_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_gs1_digital_link_gtin(const char *uri,size_t n,char out[15]);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_GS1_DIGITAL_LINK) && !defined(MULIB_GS1_DIGITAL_LINK_IMPLEMENTED)
#define MULIB_GS1_DIGITAL_LINK_IMPLEMENTED
int mulib_gs1_digital_link_gtin(const char *uri,size_t n,char out[15]) {
    if(!uri||!out||n<8||memcmp(uri,"https://",8))return 0;
    size_t i=8;
    while(i<n&&uri[i]!='/'){
        if((unsigned char)uri[i]<=32||uri[i]=='?'||uri[i]=='#'||uri[i]=='@')return 0;
        i++;
    }
    if(i==8||n-i<18||memcmp(uri+i,"/01/",4))return 0;
    i+=4;
    unsigned sum=0;
    for(size_t j=0;j<14;j++){
        char c=uri[i+j];
        if(c<'0'||c>'9')return 0;
        sum+=(unsigned)(c-'0')*(j%2?1:3);
    }
    if(sum%10||(n>i+14&&uri[i+14]!='/'&&uri[i+14]!='?'&&uri[i+14]!='#'))return 0;
    memcpy(out,uri+i,14);
    out[14]=0;
    return 1;
}
#endif
