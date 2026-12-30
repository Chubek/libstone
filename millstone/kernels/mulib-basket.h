/* Merge quantities by product and quote identity in a bounded basket.
 * Define MULIB_IMPL_BASKET in exactly one C translation unit.
 * See manual/mulib-basket.md for scope and ownership.
 */
#ifndef MULIB_BASKET_H
#define MULIB_BASKET_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t sku,quote;uint32_t qty;} mulib_basket_line;
int mulib_basket_add(mulib_basket_line *lines,size_t *n,size_t cap,mulib_basket_line line);
int mulib_basket_remove(mulib_basket_line *lines,size_t *n,size_t i,uint32_t qty);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_BASKET) && !defined(MULIB_BASKET_IMPLEMENTED)
#define MULIB_BASKET_IMPLEMENTED
int mulib_basket_add(mulib_basket_line *lines,size_t *n,size_t cap,mulib_basket_line line) {
    if(!lines||!n||*n>cap||!line.sku||!line.quote||!line.qty)return 0;
    for(size_t i=0;i<*n;i++)if(lines[i].sku==line.sku&&lines[i].quote==line.quote){
        if(line.qty>UINT32_MAX-lines[i].qty)return 0;
        lines[i].qty+=line.qty;
        return 1;
    }
    if(*n==cap)return 0;
    lines[(*n)++]=line;
    return 1;
}
int mulib_basket_remove(mulib_basket_line *lines,size_t *n,size_t i,uint32_t qty){
    if(!lines||!n||i>=*n||!qty||qty>lines[i].qty)return 0;
    lines[i].qty-=qty;
    if(!lines[i].qty){
        memmove(lines+i,lines+i+1,(*n-i-1)*sizeof *lines);
        --*n;
    }
    return 1;
}
#endif
