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
