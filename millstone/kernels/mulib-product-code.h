/* Classify checked GTIN and local alphanumeric product identifiers.
 * Define MULIB_IMPL_PRODUCT_CODE in exactly one C translation unit.
 * See manual/mulib-product-code.md for scope and ownership.
 */
#ifndef MULIB_PRODUCT_CODE_H
#define MULIB_PRODUCT_CODE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum {mulib_product_code_INVALID,mulib_product_code_GTIN,mulib_product_code_LOCAL} mulib_product_code_kind;
mulib_product_code_kind mulib_product_code_classify(const char *s,size_t n);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PRODUCT_CODE) && !defined(MULIB_PRODUCT_CODE_IMPLEMENTED)
#define MULIB_PRODUCT_CODE_IMPLEMENTED
mulib_product_code_kind mulib_product_code_classify(const char *s,size_t n) {
    if(!s||!n||n>64)return mulib_product_code_INVALID;
    int digits=1;
    for(size_t i=0;i<n;i++){
        char c=s[i];
        if(c<'0'||c>'9')digits=0;
        if(!((c>='0'&&c<='9')||(c>='A'&&c<='Z')||(c>='a'&&c<='z')||c=='-'||c=='_'))return mulib_product_code_INVALID;
    }
    if(digits&&(n==8||n==12||n==13||n==14)){
        unsigned sum=0,w=1;
        for(size_t i=n;i;i--){
            sum+=(unsigned)(s[i-1]-'0')*w;
            w=4-w;
        }
        return sum%10?mulib_product_code_INVALID:mulib_product_code_GTIN;
    }
    return mulib_product_code_LOCAL;
}
#endif
