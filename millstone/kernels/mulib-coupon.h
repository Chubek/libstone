/* Consume coupon usage within an effective interval and usage limit.
 * Define MULIB_IMPL_COUPON in exactly one C translation unit.
 * See manual/mulib-coupon.md for scope and ownership.
 */
#ifndef MULIB_COUPON_H
#define MULIB_COUPON_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t start,end;uint32_t limit,used;} mulib_coupon_state;
int mulib_coupon_redeem(mulib_coupon_state *s,uint64_t now);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_COUPON) && !defined(MULIB_COUPON_IMPLEMENTED)
#define MULIB_COUPON_IMPLEMENTED
int mulib_coupon_redeem(mulib_coupon_state *s,uint64_t now){
    if(!s||now<s->start||now>=s->end||s->used>=s->limit)return 0;
    s->used++;
    return 1;
}
#endif
