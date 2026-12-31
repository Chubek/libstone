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

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_GS1_EXT_H
#define MULIB_GS1_EXT_H
#include "detail/mulib-intellimart-core.h"
#include "mulib-gtin.h"
/* Validated four-AI subset. Date interpretation takes the caller's century. */
static inline int mulib_gs1_field_valid(mulib_gs1_field f,unsigned century) {
    if(!f.value||!f.len||f.ai[2])return 0;
    if(f.ai[0]=='0'&&f.ai[1]=='1')return f.len==14&&mulib_gtin_valid(f.value,14);
    if(f.ai[0]=='1'&&f.ai[1]=='7'){
        if(f.len!=6||century>9900||century%100)return 0;
        for(size_t i=0;i<6;i++)if(f.value[i]<'0'||f.value[i]>'9')return 0;
        unsigned y=century+(unsigned)(f.value[0]-'0')*10+(unsigned)(f.value[1]-'0'),m=(unsigned)(f.value[2]-'0')*10+(unsigned)(f.value[3]-'0'),d=(unsigned)(f.value[4]-'0')*10+(unsigned)(f.value[5]-'0');
        static const uint8_t days[]={31,28,31,30,31,30,31,31,30,31,30,31};
        if(!m||m>12)return 0;
        return d<=days[m-1]+(unsigned)(m==2&&y%4==0&&(y%100!=0||y%400==0));
    }
    if(!((f.ai[0]=='1'&&f.ai[1]=='0')||(f.ai[0]=='2'&&f.ai[1]=='1'))||f.len>20)return 0;
    for(size_t i=0;i<f.len;i++)if((unsigned char)f.value[i]<33||(unsigned char)f.value[i]>126)return 0;
    return 1;
}
static inline int mulib_gs1_parse_raw(const char *s,size_t n,unsigned century,mulib_gs1_field *out,size_t cap,size_t *count) {
    if(!s||!out||!count||!n)return 0;
    mulib_gs1_field fields[4];size_t pos=0,k=0;unsigned seen=0;
    while(pos<n){
        if(n-pos<3||k==4)return 0;
        char a=s[pos],b=s[pos+1];pos+=2;size_t len=0;unsigned bit;
        if(a=='0'&&b=='1'){len=14;bit=1;}
        else if(a=='1'&&b=='7'){len=6;bit=2;}
        else if(a=='1'&&b=='0'){bit=4;}
        else if(a=='2'&&b=='1'){bit=8;}
        else return 0;
        if(seen&bit)return 0;
        seen|=bit;
        if(!len){while(len<n-pos&&s[pos+len]!=29)len++;if(!len||len>20)return 0;}
        if(len>n-pos)return 0;
        fields[k].ai[0]=a;fields[k].ai[1]=b;fields[k].ai[2]=0;fields[k].value=s+pos;fields[k].len=len;
        if(!mulib_gs1_field_valid(fields[k],century))return 0;
        k++;pos+=len;
        if(pos<n&&s[pos]==29){if(bit<4||pos+1==n)return 0;pos++;}
    }
    if(k>cap)return 0;
    memcpy(out,fields,k*sizeof(*fields));*count=k;return 1;
}
#endif /* MULIB_GS1_EXT_H */
