/* Calculate structured receipt totals with checked arithmetic.
 * Define MULIB_IMPL_RECEIPT in exactly one C translation unit.
 * See manual/mulib-receipt.md for scope and ownership.
 */
#ifndef MULIB_RECEIPT_H
#define MULIB_RECEIPT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint32_t subtotal,discount,tax;} mulib_receipt_line;
typedef struct {uint64_t subtotal,discount,tax,total;} mulib_receipt_totals;
int mulib_receipt_sum(const mulib_receipt_line *l,size_t n,mulib_receipt_totals *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RECEIPT) && !defined(MULIB_RECEIPT_IMPLEMENTED)
#define MULIB_RECEIPT_IMPLEMENTED
int mulib_receipt_sum(const mulib_receipt_line *l,size_t n,mulib_receipt_totals *out){
    if(!l||!out||n>UINT32_MAX)return 0;
    mulib_receipt_totals r={
    0,0,0,0}
    ;
    for(size_t i=0;i<n;i++){
        if(l[i].discount>l[i].subtotal)return 0;
        r.subtotal+=l[i].subtotal;
        r.discount+=l[i].discount;
        r.tax+=l[i].tax;
    }
    if(r.tax>UINT64_MAX-(r.subtotal-r.discount))return 0;
    r.total=r.subtotal-r.discount+r.tax;
    *out=r;
    return 1;
}
#endif
