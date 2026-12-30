/* Parse parenthesized human-readable GS1 element strings for AIs 01, 17, 10, 21.
 * Define MULIB_IMPL_GS1 in exactly one C translation unit.
 * See manual/mulib-gs1.md for scope and ownership.
 */
#ifndef MULIB_GS1_H
#define MULIB_GS1_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {char ai[3];const char *value;size_t len;} mulib_gs1_field;
int mulib_gs1_parse(const char *s,size_t n,mulib_gs1_field *out,size_t cap,size_t *count);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_GS1) && !defined(MULIB_GS1_IMPLEMENTED)
#define MULIB_GS1_IMPLEMENTED
int mulib_gs1_parse(const char *s,size_t n,mulib_gs1_field *out,size_t cap,size_t *count) {
    if(!s||!out||!count)return 0;
    size_t i=0,k=0;
    unsigned seen=0;
    while(i<n){
        if(n-i<4||s[i]!='('||s[i+3]!=')'||k==cap)return 0;
        char a=s[i+1],b=s[i+2];
        unsigned bit=0;
        size_t max=0,exact=0;
        if(a=='0'&&b=='1'){
            bit=1;
            exact=max=14;
        }
        else if(a=='1'&&b=='7'){
            bit=2;
            exact=max=6;
        }
        else if(a=='1'&&b=='0'){
            bit=4;
            max=20;
        }
        else if(a=='2'&&b=='1'){
            bit=8;
            max=20;
        }
        else return 0;
        if(seen&bit)return 0;
        seen|=bit;
        i+=4;
        size_t j=i;
        while(i<n&&s[i]!='('){
            if((unsigned char)s[i]<33||(unsigned char)s[i]>126||s[i]==')'||(exact&&(s[i]<'0'||s[i]>'9')))return 0;
            i++;
        }
        if(i==j||i-j>max||(exact&&i-j!=exact))return 0;
        out[k++]=(mulib_gs1_field){
            {
            a,b,0}
        ,s+j,i-j}
        ;
    }
    *count=k;
    return k!=0;
}
#endif
