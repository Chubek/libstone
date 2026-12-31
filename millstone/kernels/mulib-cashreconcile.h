/* Count denomination inventory and reconcile a cash drawer. */
#ifndef MULIB_CASHRECONCILE_H
#define MULIB_CASHRECONCILE_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint64_t minor,count;} mulib_cashreconcile_denom;
typedef struct {uint64_t opening,sales,paid_in,refunds,paid_out;} mulib_cashreconcile_flow;
typedef struct {uint64_t expected,counted;int64_t variance;} mulib_cashreconcile_result;
static inline int mulib_cashreconcile_close(mulib_cashreconcile_flow f,const mulib_cashreconcile_denom *d,size_t n,mulib_cashreconcile_result *out) {
    uint64_t expect,spent,count=0,v;int64_t delta;
    if(!out||(!d&&n)||!mulib_im_add(f.opening,f.sales,&expect)||!mulib_im_add(expect,f.paid_in,&expect)||!mulib_im_add(f.refunds,f.paid_out,&spent)||spent>expect)return 0;
    expect-=spent;
    for(size_t i=0;i<n;i++){
        if(!d[i].minor)return 0;
        for(size_t j=0;j<i;j++)if(d[i].minor==d[j].minor)return 0;
        if(!mulib_im_mul(d[i].minor,d[i].count,&v)||!mulib_im_add(count,v,&count))return 0;
    }
    if(!mulib_im_delta(expect,count,&delta))return 0;
    out->expected=expect;out->counted=count;out->variance=delta;return 1;
}
#endif /* MULIB_CASHRECONCILE_H */
