/* Compute phase means and multiplicative seasonal factors for complete periods.
 * Define MULIB_IMPL_DEMAND_SEASONALITY in exactly one C translation unit.
 * See manual/mulib-demand-seasonality.md for scope and ownership.
 */
#ifndef MULIB_DEMAND_SEASONALITY_H
#define MULIB_DEMAND_SEASONALITY_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_demand_seasonality_factors(const double *x,size_t n,size_t period,double *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_DEMAND_SEASONALITY) && !defined(MULIB_DEMAND_SEASONALITY_IMPLEMENTED)
#define MULIB_DEMAND_SEASONALITY_IMPLEMENTED
int mulib_demand_seasonality_factors(const double *x,size_t n,size_t period,double *out){
    if(!x||!out||!period||n<period||n%period)return 0;
    double all=0;
    for(size_t i=0;i<n;i++){
        if(!isfinite(x[i])||x[i]<0)return 0;
        all+=x[i];
    }
    if(!isfinite(all)||all<=0)return 0;
    for(size_t j=0;j<period;j++){
        double v=0;
        for(size_t i=j;i<n;i+=period)v+=x[i];
        out[j]=(v/(double)(n/period))/(all/(double)n);
    }
    return 1;
}
#endif
