/* Order-up-to replenishment with lead demand, case multiples and supplier constraints. */
#ifndef MULIB_REPLENISHMENT_H
#define MULIB_REPLENISHMENT_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint64_t onhand,inbound,committed,lead_demand,safety,review_demand,minimum,multiple,maximum;} mulib_replenishment_input;
typedef struct {uint64_t reorder_level,target,quantity,shortfall;} mulib_replenishment_result;
static inline int mulib_replenishment_plan(mulib_replenishment_input x,mulib_replenishment_result *out) {
    uint64_t supply,reorder,target,need,q=0;
    if(!out||!x.multiple||!mulib_im_add(x.onhand,x.inbound,&supply)||!mulib_im_add(x.lead_demand,x.safety,&reorder)||!mulib_im_add(reorder,x.review_demand,&target))return 0;
    uint64_t position=supply>=x.committed?supply-x.committed:0,backlog=supply>=x.committed?0:x.committed-supply;
    need=0;
    if(position<=reorder){
        if(!mulib_im_add(target-position,backlog,&need))return 0;
        if(need){
            q=need>x.minimum?need:x.minimum;
            uint64_t rem=q%x.multiple;
            if(rem&&!mulib_im_add(q,x.multiple-rem,&q))return 0;
            if(x.maximum&&q>x.maximum){q=x.maximum-x.maximum%x.multiple;if(q<x.minimum)q=0;}
        }
    }
    out->reorder_level=reorder;out->target=target;out->quantity=q;out->shortfall=need>q?need-q:0;return 1;
}
#endif /* MULIB_REPLENISHMENT_H */
