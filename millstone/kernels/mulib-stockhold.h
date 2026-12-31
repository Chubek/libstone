/* Identified inventory holds with expiry and bounded consumption. */
#ifndef MULIB_STOCKHOLD_H
#define MULIB_STOCKHOLD_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint64_t id,sku,lot,quantity,used,expiry;unsigned closed;} mulib_stockhold_entry;
typedef struct {mulib_stockhold_entry *items;size_t count,capacity;} mulib_stockhold_book;
static inline int mulib_stockhold_reserved(const mulib_stockhold_book *b,uint64_t sku,uint64_t lot,uint64_t now,uint64_t *out) {
    if(!b||!b->items||b->count>b->capacity||!out)return 0;
    uint64_t total=0;
    for(size_t i=0;i<b->count;i++){
        const mulib_stockhold_entry *e=b->items+i;
        if(e->used>e->quantity||e->closed>1)return 0;
        if(!e->closed&&e->expiry>now&&e->sku==sku&&e->lot==lot&&!mulib_im_add(total,e->quantity-e->used,&total))return 0;
    }
    *out=total;return 1;
}
static inline int mulib_stockhold_reserve(mulib_stockhold_book *b,uint64_t id,uint64_t sku,uint64_t lot,uint64_t qty,uint64_t expiry,uint64_t now,uint64_t onhand) {
    uint64_t held;
    if(!id||!sku||!lot||!qty||expiry<=now||!mulib_stockhold_reserved(b,sku,lot,now,&held))return 0;
    for(size_t i=0;i<b->count;i++)if(b->items[i].id==id){
        const mulib_stockhold_entry *e=b->items+i;
        return e->sku==sku&&e->lot==lot&&e->quantity==qty&&e->expiry==expiry?2:0;
    }
    if(b->count==b->capacity||held>onhand||qty>onhand-held)return 0;
    mulib_stockhold_entry *e=b->items+b->count++;
    e->id=id;e->sku=sku;e->lot=lot;e->quantity=qty;e->used=0;e->expiry=expiry;e->closed=0;return 1;
}
static inline int mulib_stockhold_consume(mulib_stockhold_book *b,uint64_t id,uint64_t now,uint64_t qty) {
    if(!b||!b->items||b->count>b->capacity||!id||!qty)return 0;
    for(size_t i=0;i<b->count;i++)if(b->items[i].id==id){
        mulib_stockhold_entry *e=b->items+i;
        if(e->closed||e->expiry<=now||e->used>e->quantity||qty>e->quantity-e->used)return 0;
        e->used+=qty;if(e->used==e->quantity)e->closed=1;return 1;
    }
    return 0;
}
static inline int mulib_stockhold_release(mulib_stockhold_book *b,uint64_t id) {
    if(!b||!b->items||b->count>b->capacity||!id)return 0;
    for(size_t i=0;i<b->count;i++)if(b->items[i].id==id){
        if(b->items[i].closed)return 2;
        b->items[i].closed=1;return 1;
    }
    return 0;
}
#endif /* MULIB_STOCKHOLD_H */
