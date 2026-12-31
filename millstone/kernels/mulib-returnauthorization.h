/* Bound cumulative sale-line returns and monetary refunds with idempotent authorization. */
#ifndef MULIB_RETURNAUTHORIZATION_H
#define MULIB_RETURNAUTHORIZATION_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint64_t sale,line,quantity,paid;} mulib_returnauthorization_sale;
typedef struct {uint64_t id,sale,line,quantity,refund;} mulib_returnauthorization_entry;
typedef struct {mulib_returnauthorization_entry *entries;size_t count,capacity;} mulib_returnauthorization_book;
static inline int mulib_returnauthorization_post(mulib_returnauthorization_book *b,mulib_returnauthorization_sale sale,uint64_t id,uint64_t qty,uint64_t refund) {
    if(!b||!b->entries||b->count>b->capacity||!sale.sale||!sale.line||!sale.quantity||!id||!qty)return 0;
    uint64_t q=0,r=0;
    for(size_t i=0;i<b->count;i++){
        const mulib_returnauthorization_entry *e=b->entries+i;
        if(e->id==id)return e->sale==sale.sale&&e->line==sale.line&&e->quantity==qty&&e->refund==refund?2:0;
        if(e->sale==sale.sale&&e->line==sale.line&&(!mulib_im_add(q,e->quantity,&q)||!mulib_im_add(r,e->refund,&r)))return 0;
    }
    if(b->count==b->capacity||q>sale.quantity||qty>sale.quantity-q||r>sale.paid||refund>sale.paid-r)return 0;
    mulib_returnauthorization_entry *e=b->entries+b->count++;e->id=id;e->sale=sale.sale;e->line=sale.line;e->quantity=qty;e->refund=refund;return 1;
}
#endif /* MULIB_RETURNAUTHORIZATION_H */
