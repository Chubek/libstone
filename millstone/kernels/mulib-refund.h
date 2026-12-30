/* Allocate incremental refund by original line amount and quantity.
 * Define MULIB_IMPL_REFUND in exactly one C translation unit.
 * See manual/mulib-refund.md for scope and ownership.
 */
#ifndef MULIB_REFUND_H
#define MULIB_REFUND_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint32_t charged,quantity,returned;} mulib_refund_line;
int mulib_refund_take(mulib_refund_line *l,uint32_t qty,uint32_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_REFUND) && !defined(MULIB_REFUND_IMPLEMENTED)
#define MULIB_REFUND_IMPLEMENTED
int mulib_refund_take(mulib_refund_line *l,uint32_t qty,uint32_t *out){
    if(!l||!out||!l->quantity||l->returned>l->quantity||!qty||qty>l->quantity-l->returned)return 0;
    uint32_t next=l->returned+qty;
    *out=(uint32_t)((uint64_t)l->charged*next/l->quantity-(uint64_t)l->charged*l->returned/l->quantity);
    l->returned=next;
    return 1;
}
#endif
