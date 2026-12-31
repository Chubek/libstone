/* Track sent, received, lost and remaining quantities.
 * Define MULIB_IMPL_STOCKTRANSFER in exactly one C translation unit.
 * See manual/mulib-stocktransfer.md for scope and ownership.
 */
#ifndef MULIB_STOCKTRANSFER_H
#define MULIB_STOCKTRANSFER_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t sent,received,lost;} mulib_stocktransfer_state;
int mulib_stocktransfer_record(mulib_stocktransfer_state *s,uint64_t qty,int loss);
int mulib_stocktransfer_remaining(const mulib_stocktransfer_state *s,uint64_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_STOCKTRANSFER) && !defined(MULIB_STOCKTRANSFER_IMPLEMENTED)
#define MULIB_STOCKTRANSFER_IMPLEMENTED
int mulib_stocktransfer_record(mulib_stocktransfer_state *s,uint64_t qty,int loss) {
    if(!s||s->received>s->sent||s->lost>s->sent-s->received||!qty||qty>s->sent-s->received-s->lost)return 0;
    if(loss)s->lost+=qty;
    else s->received+=qty;
    return 1;
}
int mulib_stocktransfer_remaining(const mulib_stocktransfer_state *s,uint64_t *out) {
    if(!s||!out||s->received>s->sent||s->lost>s->sent-s->received)return 0;
    *out=s->sent-s->received-s->lost;
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_STOCKTRANSFER_EXT_H
#define MULIB_STOCKTRANSFER_EXT_H
#include "detail/mulib-intellimart-core.h"
typedef struct {uint64_t id,quantity;int loss;} mulib_stocktransfer_update;
static inline int mulib_stocktransfer_once(mulib_stocktransfer_state *s,mulib_stocktransfer_update *log,size_t *count,size_t cap,mulib_stocktransfer_update event) {
    if(!s||!log||!count||*count>cap||!event.id||!event.quantity||(event.loss!=0&&event.loss!=1))return 0;
    for(size_t i=0;i<*count;i++)if(log[i].id==event.id)return log[i].quantity==event.quantity&&log[i].loss==event.loss?2:0;
    if(*count==cap||!mulib_stocktransfer_record(s,event.quantity,event.loss))return 0;
    log[(*count)++]=event;return 1;
}
#endif /* MULIB_STOCKTRANSFER_EXT_H */
