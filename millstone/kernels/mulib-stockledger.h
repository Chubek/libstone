/* In-memory conserved stock movement ledger with duplicate identity checks.
 * Define MULIB_IMPL_STOCKLEDGER in exactly one C translation unit.
 * See manual/mulib-stockledger.md for scope and ownership.
 */
#ifndef MULIB_STOCKLEDGER_H
#define MULIB_STOCKLEDGER_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t id,source,destination,resource,lot;uint32_t quantity;} mulib_stockledger_move;
typedef struct {mulib_stockledger_move *data;size_t count,capacity;} mulib_stockledger_ledger;
int mulib_stockledger_balance(const mulib_stockledger_ledger *l,uint64_t account,uint64_t resource,uint64_t lot,int64_t *out);
int mulib_stockledger_post(mulib_stockledger_ledger *l,mulib_stockledger_move m);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_STOCKLEDGER) && !defined(MULIB_STOCKLEDGER_IMPLEMENTED)
#define MULIB_STOCKLEDGER_IMPLEMENTED
int mulib_stockledger_balance(const mulib_stockledger_ledger *l,uint64_t account,uint64_t resource,uint64_t lot,int64_t *out) {
    if(!l||!out||!l->data||l->count>l->capacity)return 0;
    int64_t v=0;
    for(size_t i=0;i<l->count;i++){
        const mulib_stockledger_move *m=&l->data[i];
        if(m->resource!=resource||m->lot!=lot)continue;
        int64_t d=m->destination==account?(int64_t)m->quantity:m->source==account?-(int64_t)m->quantity:0;
        if((d>0&&v>INT64_MAX-d)||(d<0&&v<INT64_MIN-d))return 0;
        v+=d;
    }
    *out=v;
    return 1;
}
int mulib_stockledger_post(mulib_stockledger_ledger *l,mulib_stockledger_move m) {
    if(!l||!l->data||l->count>l->capacity||!m.id||!m.resource||!m.lot||m.source==m.destination||!m.quantity)return 0;
    for(size_t i=0;i<l->count;i++){
        const mulib_stockledger_move *x=&l->data[i];
        if(x->id==m.id)return x->source==m.source&&x->destination==m.destination&&x->resource==m.resource&&x->lot==m.lot&&x->quantity==m.quantity?2:0;
    }
    int64_t a,b;
    if(l->count==l->capacity||!mulib_stockledger_balance(l,m.source,m.resource,m.lot,&a)||!mulib_stockledger_balance(l,m.destination,m.resource,m.lot,&b)||a<INT64_MIN+(int64_t)m.quantity||b>INT64_MAX-(int64_t)m.quantity||(m.source&&a<(int64_t)m.quantity))return 0;
    l->data[l->count++]=m;
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_STOCKLEDGER_EXT_H
#define MULIB_STOCKLEDGER_EXT_H
#include "detail/mulib-intellimart-core.h"
/* Publish all movements or restore the original logical count. */
static inline int mulib_stockledger_batch(mulib_stockledger_ledger *l,const mulib_stockledger_move *moves,size_t n) {
    if(!l||!l->data||l->count>l->capacity||(!moves&&n))return 0;
    size_t old=l->count;
    for(size_t i=0;i<n;i++)if(!mulib_stockledger_post(l,moves[i])){l->count=old;return 0;}
    return 1;
}
#endif /* MULIB_STOCKLEDGER_EXT_H */
