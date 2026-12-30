/* Choose the best eligible single nonstacking percent or fixed discount.
 * Define MULIB_IMPL_PROMOTION in exactly one C translation unit.
 * See manual/mulib-promotion.md for scope and ownership.
 */
#ifndef MULIB_PROMOTION_H
#define MULIB_PROMOTION_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t id;uint32_t min_subtotal,value;int percent;int eligible;} mulib_promotion_rule;
int mulib_promotion_best(const mulib_promotion_rule *r,size_t n,uint32_t subtotal,uint32_t *discount,uint64_t *id);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PROMOTION) && !defined(MULIB_PROMOTION_IMPLEMENTED)
#define MULIB_PROMOTION_IMPLEMENTED
int mulib_promotion_best(const mulib_promotion_rule *r,size_t n,uint32_t subtotal,uint32_t *discount,uint64_t *id){
    if(!r||!discount||!id)return 0;
    uint32_t best=0;
    uint64_t key=0;
    for(size_t i=0;i<n;i++){
        if(!r[i].eligible||subtotal<r[i].min_subtotal)continue;
        if(!r[i].id||(r[i].percent&&r[i].value>10000))return 0;
        uint32_t d=r[i].percent?(uint32_t)((uint64_t)subtotal*r[i].value/10000):r[i].value;
        if(d>subtotal)d=subtotal;
        if(d>best||(d==best&&d&&r[i].id<key)){
            best=d;
            key=r[i].id;
        }
    }
    *discount=best;
    *id=key;
    return 1;
}
#endif
