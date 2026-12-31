/* Atomic purchase-order receipt posting with receipt identity. */
#ifndef MULIB_GOODSRECEIPT_H
#define MULIB_GOODSRECEIPT_H
#include "detail/mulib-intellimart-core.h"

#include "mulib-purchaseorder.h"
typedef struct {uint64_t sku,quantity;} mulib_goodsreceipt_item;
typedef struct {uint64_t id,order;size_t first,count;} mulib_goodsreceipt_record;
typedef struct {mulib_goodsreceipt_record *records;size_t count,capacity;mulib_goodsreceipt_item *items;size_t used,item_capacity;} mulib_goodsreceipt_log;
static inline int mulib_goodsreceipt_post(mulib_goodsreceipt_log *g,mulib_purchaseorder *p,uint64_t id,const mulib_goodsreceipt_item *items,size_t n) {
    if(!g||!p||!id||!items||!n||!g->records||!g->items||g->count>g->capacity||g->used>g->item_capacity||!mulib_purchaseorder_valid(p))return 0;
    for(size_t i=0;i<g->count;i++){
        const mulib_goodsreceipt_record *r=g->records+i;
        if(r->first>g->used||r->count>g->used-r->first)return 0;
        if(r->id==id){
            if(r->order!=p->id||r->count!=n)return 0;
            for(size_t j=0;j<n;j++)if(items[j].sku!=g->items[r->first+j].sku||items[j].quantity!=g->items[r->first+j].quantity)return 0;
            return 2;
        }
    }
    if(p->state!=MULIB_PO_OPEN||g->count==g->capacity||n>g->item_capacity-g->used)return 0;
    for(size_t i=0;i<n;i++){
        if(!items[i].quantity)return 0;
        for(size_t j=0;j<i;j++)if(items[i].sku==items[j].sku)return 0;
        size_t k=0;while(k<p->count&&p->lines[k].sku!=items[i].sku)k++;
        if(k==p->count||items[i].quantity>p->lines[k].ordered-p->lines[k].received-p->lines[k].cancelled)return 0;
    }
    for(size_t i=0;i<n;i++)for(size_t k=0;k<p->count;k++)if(p->lines[k].sku==items[i].sku)p->lines[k].received+=items[i].quantity;
    memmove(g->items+g->used,items,n*sizeof(*items));
    g->records[g->count].id=id;g->records[g->count].order=p->id;g->records[g->count].first=g->used;g->records[g->count].count=n;
    g->count++;g->used+=n;return 1;
}
#endif /* MULIB_GOODSRECEIPT_H */
