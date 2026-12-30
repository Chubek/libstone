/* Calculate mean lead-time demand plus safety stock.
 * Define MULIB_IMPL_REORDERPOINT in exactly one C translation unit.
 * See manual/mulib-reorderpoint.md for scope and ownership.
 */
#ifndef MULIB_REORDERPOINT_H
#define MULIB_REORDERPOINT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_reorderpoint_estimate(double mean,double lead,double safety,double *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_REORDERPOINT) && !defined(MULIB_REORDERPOINT_IMPLEMENTED)
#define MULIB_REORDERPOINT_IMPLEMENTED
int mulib_reorderpoint_estimate(double mean,double lead,double safety,double *out){
    if(!out||!isfinite(mean)||!isfinite(lead)||!isfinite(safety)||mean<0||lead<0||safety<0)return 0;
    double v=mean*lead+safety;
    if(!isfinite(v))return 0;
    *out=v;
    return 1;
}
#endif
