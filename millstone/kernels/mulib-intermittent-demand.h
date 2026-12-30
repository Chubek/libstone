/* Croston and bias-adjusted SBA forecast updates.
 * Define MULIB_IMPL_INTERMITTENT_DEMAND in exactly one C translation unit.
 * See manual/mulib-intermittent-demand.md for scope and ownership.
 */
#ifndef MULIB_INTERMITTENT_DEMAND_H
#define MULIB_INTERMITTENT_DEMAND_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {double size,interval;uint64_t gap;int initialized;} mulib_intermittent_demand_state;
int mulib_intermittent_demand_update(mulib_intermittent_demand_state *s,double y,double alpha,double *croston,double *sba);

typedef struct {double probability,size;int initialized;} mulib_intermittent_demand_tsb;
int mulib_intermittent_demand_tsb_update(mulib_intermittent_demand_tsb *s,double y,double alpha,double beta,double *forecast);

#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_INTERMITTENT_DEMAND) && !defined(MULIB_INTERMITTENT_DEMAND_IMPLEMENTED)
#define MULIB_INTERMITTENT_DEMAND_IMPLEMENTED
int mulib_intermittent_demand_update(mulib_intermittent_demand_state *s,double y,double alpha,double *croston,double *sba){
    if(!s||!croston||!sba||!isfinite(y)||!isfinite(alpha)||y<0||alpha<=0||alpha>1||s->gap==UINT64_MAX||(s->initialized&&(!isfinite(s->size)||!isfinite(s->interval)||s->size<0||s->interval<=0)))return 0;
    mulib_intermittent_demand_state x=*s;
    x.gap++;
    if(y>0){
        if(!x.initialized){
            x.size=y;
            x.interval=(double)x.gap;
            x.initialized=1;
        }
        else{
            x.size+=(y-x.size)*alpha;
            x.interval+=((double)x.gap-x.interval)*alpha;
        }
        x.gap=0;
    }
    double v=x.initialized?x.size/x.interval:0;
    if(!isfinite(v))return 0;
    *croston=v;
    *sba=(1-alpha/2)*v;
    *s=x;
    return 1;
}

int mulib_intermittent_demand_tsb_update(mulib_intermittent_demand_tsb *s,double y,double alpha,double beta,double *forecast)
{
    if(!s||!forecast||!isfinite(y)||!isfinite(alpha)||!isfinite(beta)||y<0||alpha<=0||alpha>1||beta<=0||beta>1)return 0;
    mulib_intermittent_demand_tsb v=*s;
    if(v.initialized&&(!isfinite(v.probability)||!isfinite(v.size)||v.probability<0||v.probability>1||v.size<0))return 0;
    if(!v.initialized){v.probability=y>0?1:0;v.size=y;v.initialized=1;}
    else{v.probability+=beta*((y>0?1.0:0.0)-v.probability);if(y>0)v.size+=alpha*(y-v.size);}
    double result=v.probability*v.size;
    if(!isfinite(result))return 0;
    *s=v;*forecast=result;return 1;
}

#endif
