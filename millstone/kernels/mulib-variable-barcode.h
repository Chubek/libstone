/* Decode a configurable decimal prefix/item/measure layout with modulo-10 checksum.
 * Define MULIB_IMPL_VARIABLE_BARCODE in exactly one C translation unit.
 * See manual/mulib-variable-barcode.md for scope and ownership.
 */
#ifndef MULIB_VARIABLE_BARCODE_H
#define MULIB_VARIABLE_BARCODE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint32_t item,measure;} mulib_variable_barcode_result;
int mulib_variable_barcode_parse(const char *s,size_t n,const char *prefix,size_t pn,size_t items,size_t values,mulib_variable_barcode_result *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VARIABLE_BARCODE) && !defined(MULIB_VARIABLE_BARCODE_IMPLEMENTED)
#define MULIB_VARIABLE_BARCODE_IMPLEMENTED
int mulib_variable_barcode_parse(const char *s,size_t n,const char *prefix,size_t pn,size_t items,size_t values,mulib_variable_barcode_result *out) {
    if(!s||!prefix||!out||!pn||!items||!values||items>9||values>9||pn>n||n-pn!=items+values+1||memcmp(s,prefix,pn))return 0;
    unsigned sum=0,w=1;
    for(size_t i=n;i;i--){
        char c=s[i-1];
        if(c<'0'||c>'9')return 0;
        sum=(sum+(unsigned)(c-'0')*w)%10;
        w=4-w;
    }
    if(sum)return 0;
    uint32_t a=0,b=0;
    for(size_t i=0;i<items;i++)a=a*10+(unsigned)(s[pn+i]-'0');
    for(size_t i=0;i<values;i++)b=b*10+(unsigned)(s[pn+items+i]-'0');
    *out=(mulib_variable_barcode_result){
    a,b}
    ;
    return 1;
}
#endif
