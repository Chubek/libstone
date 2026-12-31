/* Purchase order line reconciliation and lifecycle. */
#ifndef MULIB_PURCHASEORDER_H
#define MULIB_PURCHASEORDER_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint64_t sku,ordered,received,cancelled,unit_price;} mulib_purchaseorder_line;
typedef struct {uint64_t id;mulib_purchaseorder_line *lines;size_t count;unsigned state;} mulib_purchaseorder;
enum {MULIB_PO_DRAFT,MULIB_PO_OPEN,MULIB_PO_CLOSED};
static inline int mulib_purchaseorder_valid(const mulib_purchaseorder *p) {
    if(!p||!p->id||!p->lines||!p->count||p->state>MULIB_PO_CLOSED)return 0;
    for(size_t i=0;i<p->count;i++) {
        const mulib_purchaseorder_line *l=p->lines+i;
        if(!l->sku||!l->ordered||l->received>l->ordered||l->cancelled>l->ordered-l->received)return 0;
        if(p->state==MULIB_PO_DRAFT&&(l->received||l->cancelled))return 0;
        if(p->state==MULIB_PO_CLOSED&&l->received+l->cancelled!=l->ordered)return 0;
        for(size_t j=0;j<i;j++)if(p->lines[j].sku==l->sku)return 0;
    }
    return 1;
}
static inline int mulib_purchaseorder_total(const mulib_purchaseorder *p,uint64_t *v) {
    if(!v||!mulib_purchaseorder_valid(p))return 0;
    uint64_t total=0,x;
    for(size_t i=0;i<p->count;i++){
        const mulib_purchaseorder_line *l=p->lines+i;
        if(!mulib_im_mul(l->ordered-l->cancelled,l->unit_price,&x)||!mulib_im_add(total,x,&total))return 0;
    }
    *v=total;return 1;
}
static inline int mulib_purchaseorder_open(mulib_purchaseorder *p) {
    if(!mulib_purchaseorder_valid(p)||p->state!=MULIB_PO_DRAFT)return 0;
    p->state=MULIB_PO_OPEN;return 1;
}
static inline int mulib_purchaseorder_apply(mulib_purchaseorder *p,uint64_t sku,uint64_t qty,int cancel) {
    if(!mulib_purchaseorder_valid(p)||p->state!=MULIB_PO_OPEN||!qty||(cancel!=0&&cancel!=1))return 0;
    for(size_t i=0;i<p->count;i++)if(p->lines[i].sku==sku){
        mulib_purchaseorder_line *l=p->lines+i;
        if(qty>l->ordered-l->received-l->cancelled)return 0;
        if(cancel)l->cancelled+=qty;else l->received+=qty;return 1;
    }
    return 0;
}
static inline int mulib_purchaseorder_close(mulib_purchaseorder *p) {
    if(!mulib_purchaseorder_valid(p)||p->state!=MULIB_PO_OPEN)return 0;
    for(size_t i=0;i<p->count;i++)if(p->lines[i].received+p->lines[i].cancelled!=p->lines[i].ordered)return 0;
    p->state=MULIB_PO_CLOSED;return 1;
}
#endif /* MULIB_PURCHASEORDER_H */
