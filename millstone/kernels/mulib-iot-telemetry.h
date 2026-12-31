/* Online telemetry statistics with time gaps and threshold excursions. */
#ifndef MULIB_IOT_TELEMETRY_H
#define MULIB_IOT_TELEMETRY_H
#include "detail/mulib-intellimart-core.h"

typedef struct {double low,high;uint64_t max_gap;} mulib_iot_telemetry_policy;
typedef struct {uint64_t count,last,missing_time,excursion_time,excursions;double min,max,mean,m2,last_value;unsigned outside;} mulib_iot_telemetry_state;
static inline int mulib_iot_telemetry_add(mulib_iot_telemetry_state *s,mulib_iot_telemetry_policy p,uint64_t now,double value) {
    if(!s||!isfinite(value)||!isfinite(p.low)||!isfinite(p.high)||p.low>p.high||!p.max_gap||s->count==UINT64_MAX||(s->count&&(now<=s->last||!isfinite(s->mean)||!isfinite(s->m2)||s->m2<0||!isfinite(s->min)||!isfinite(s->max)||!isfinite(s->last_value)||s->outside>1)))return 0;
    mulib_iot_telemetry_state x=*s;
    unsigned outside=(unsigned)(value<p.low||value>p.high);
    if(x.count){
        uint64_t dt=now-x.last;
        if(dt>p.max_gap){if(!mulib_im_add(x.missing_time,dt,&x.missing_time))return 0;}
        else if(x.outside&&!mulib_im_add(x.excursion_time,dt,&x.excursion_time))return 0;
        if(value<x.min)x.min=value;
        if(value>x.max)x.max=value;
        if(outside&&(!x.outside||dt>p.max_gap)&&!mulib_im_add(x.excursions,1,&x.excursions))return 0;
        double d=value-x.mean;x.mean+=d/(double)(x.count+1);x.m2+=d*(value-x.mean);
        if(!isfinite(x.mean)||!isfinite(x.m2))return 0;
    }else{
        memset(&x,0,sizeof x);x.min=x.max=x.mean=value;x.excursions=outside;
    }
    x.count++;x.last=now;x.last_value=value;x.outside=outside;*s=x;return 1;
}
static inline int mulib_iot_telemetry_variance(const mulib_iot_telemetry_state *s,double *out) {
    if(!s||!out||s->count<2||!isfinite(s->m2)||s->m2<0)return 0;
    *out=s->m2/(double)(s->count-1);return 1;
}
#endif /* MULIB_IOT_TELEMETRY_H */
