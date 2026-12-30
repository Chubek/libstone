/* Payment attempt state machine with explicit unknown and reversal pathways.
 * Define MULIB_IMPL_PAYATTEMPT in exactly one C translation unit.
 * See manual/mulib-payattempt.md for scope and ownership.
 */
#ifndef MULIB_PAYATTEMPT_H
#define MULIB_PAYATTEMPT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum {mulib_payattempt_PENDING,mulib_payattempt_UNKNOWN,mulib_payattempt_APPROVED,mulib_payattempt_DECLINED,mulib_payattempt_COMMITTED,mulib_payattempt_REVERSED} mulib_payattempt_phase;
int mulib_payattempt_transition(mulib_payattempt_phase *p,mulib_payattempt_phase next);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PAYATTEMPT) && !defined(MULIB_PAYATTEMPT_IMPLEMENTED)
#define MULIB_PAYATTEMPT_IMPLEMENTED
int mulib_payattempt_transition(mulib_payattempt_phase *p,mulib_payattempt_phase next){
    if(!p||next<mulib_payattempt_PENDING||next>mulib_payattempt_REVERSED||*p<mulib_payattempt_PENDING||*p>mulib_payattempt_REVERSED)return 0;
    if(next==*p)return 2;
    int allowed=(*p==mulib_payattempt_PENDING&&(next==mulib_payattempt_UNKNOWN||next==mulib_payattempt_APPROVED||next==mulib_payattempt_DECLINED))||(*p==mulib_payattempt_UNKNOWN&&(next==mulib_payattempt_APPROVED||next==mulib_payattempt_DECLINED))||(*p==mulib_payattempt_APPROVED&&(next==mulib_payattempt_COMMITTED||next==mulib_payattempt_REVERSED))||(*p==mulib_payattempt_COMMITTED&&next==mulib_payattempt_REVERSED);
    if(!allowed)return 0;
    *p=next;
    return 1;
}
#endif
