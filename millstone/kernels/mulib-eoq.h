/* Economic order quantity with positive holding and order costs.
 * Define MULIB_IMPL_EOQ in exactly one C translation unit.
 * See manual/mulib-eoq.md for scope and ownership.
 */
#ifndef MULIB_EOQ_H
#define MULIB_EOQ_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_eoq_estimate(double demand,double order_cost,double holding,double *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_EOQ) && !defined(MULIB_EOQ_IMPLEMENTED)
#define MULIB_EOQ_IMPLEMENTED
int mulib_eoq_estimate(double demand,double order_cost,double holding,double *out){
    if(!out||!isfinite(demand)||!isfinite(order_cost)||!isfinite(holding)||demand<0||order_cost<0||holding<=0)return 0;
    double v=sqrt(2*demand*order_cost/holding);
    if(!isfinite(v))return 0;
    *out=v;
    return 1;
}
#endif
