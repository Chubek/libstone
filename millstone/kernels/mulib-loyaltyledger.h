/* Idempotent points ledger with nonnegative balances and full reversals. */
#ifndef MULIB_LOYALTYLEDGER_H
#define MULIB_LOYALTYLEDGER_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint64_t id,account,points,reverses;unsigned debit;} mulib_loyaltyledger_entry;
typedef struct {mulib_loyaltyledger_entry *items;size_t count,capacity;} mulib_loyaltyledger;
static inline int mulib_loyaltyledger_balance(const mulib_loyaltyledger *l,uint64_t account,uint64_t *out) {
    if(!l||!l->items||l->count>l->capacity||!account||!out)return 0;
    uint64_t bal=0;
    for(size_t i=0;i<l->count;i++)if(l->items[i].account==account){
        const mulib_loyaltyledger_entry *e=l->items+i;
        if(!e->id||!e->points||e->debit>1)return 0;
        if(e->debit){if(e->points>bal)return 0;bal-=e->points;}
        else if(!mulib_im_add(bal,e->points,&bal))return 0;
    }
    *out=bal;return 1;
}
static inline int mulib_loyaltyledger_post(mulib_loyaltyledger *l,mulib_loyaltyledger_entry e) {
    uint64_t bal;
    if(!e.id||!e.points||e.debit>1||!mulib_loyaltyledger_balance(l,e.account,&bal))return 0;
    size_t original=l->count;
    for(size_t i=0;i<l->count;i++){
        const mulib_loyaltyledger_entry *p=l->items+i;
        if(p->id==e.id)return p->account==e.account&&p->points==e.points&&p->debit==e.debit&&p->reverses==e.reverses?2:0;
        if(e.reverses&&p->reverses==e.reverses)return 0;
        if(p->id==e.reverses)original=i;
    }
    if(e.reverses){
        if(original==l->count)return 0;
        const mulib_loyaltyledger_entry *p=l->items+original;
        if(p->reverses||p->account!=e.account||p->points!=e.points||p->debit==e.debit)return 0;
    }
    if(l->count==l->capacity||(e.debit?e.points>bal:e.points>UINT64_MAX-bal))return 0;
    l->items[l->count++]=e;return 1;
}
#endif /* MULIB_LOYALTYLEDGER_H */
