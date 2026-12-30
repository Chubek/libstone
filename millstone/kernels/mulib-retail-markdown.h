/* Select best contribution from enumerated price and predicted sales scenarios.
 * Define MULIB_IMPL_RETAIL_MARKDOWN in exactly one C translation unit.
 * See manual/mulib-retail-markdown.md for scope and ownership.
 */
#ifndef MULIB_RETAIL_MARKDOWN_H
#define MULIB_RETAIL_MARKDOWN_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint32_t price,units;} mulib_retail_markdown_candidate;
int mulib_retail_markdown_choose(const mulib_retail_markdown_candidate *c,size_t n,uint32_t stock,uint32_t unit_cost,uint32_t waste_cost,size_t *best,int64_t *value);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RETAIL_MARKDOWN) && !defined(MULIB_RETAIL_MARKDOWN_IMPLEMENTED)
#define MULIB_RETAIL_MARKDOWN_IMPLEMENTED
int mulib_retail_markdown_choose(const mulib_retail_markdown_candidate *c,size_t n,uint32_t stock,uint32_t unit_cost,uint32_t waste_cost,size_t *best,int64_t *value){
    if(!c||!n||!best||!value)return 0;
    size_t k=n;
    int64_t v=0;
    for(size_t i=0;i<n;i++){
        if(c[i].units>stock)return 0;
        uint64_t revenue=(uint64_t)c[i].price*c[i].units,cost=(uint64_t)unit_cost*c[i].units,waste=(uint64_t)waste_cost*(stock-c[i].units);
        if(revenue>INT64_MAX||cost>INT64_MAX||waste>INT64_MAX||cost>INT64_MAX-waste)return 0;
        int64_t score=(int64_t)revenue-(int64_t)(cost+waste);
        if(k==n||score>v){
            k=i;
            v=score;
        }
    }
    *best=k;
    *value=v;
    return 1;
}
#endif
