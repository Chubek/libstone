/* Safety stock for independent demand and constant lead time.
 * Define MULIB_IMPL_SAFETYSTOCK in exactly one C translation unit.
 * See manual/mulib-safetystock.md for scope and ownership.
 */
#ifndef MULIB_SAFETYSTOCK_H
#define MULIB_SAFETYSTOCK_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_safetystock_estimate(double sigma,double lead,double z,double *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SAFETYSTOCK) && !defined(MULIB_SAFETYSTOCK_IMPLEMENTED)
#define MULIB_SAFETYSTOCK_IMPLEMENTED
int mulib_safetystock_estimate(double sigma,double lead,double z,double *out){
    if(!out||!isfinite(sigma)||!isfinite(lead)||!isfinite(z)||sigma<0||lead<0||z<0)return 0;
    double v=z*sigma*sqrt(lead);
    if(!isfinite(v))return 0;
    *out=v;
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_SAFETYSTOCK_EXT_H
#define MULIB_SAFETYSTOCK_EXT_H
#include "detail/mulib-intellimart-core.h"
/* Independent lead-time and per-period demand uncertainties. */
static inline int mulib_safetystock_variable(double mean_demand,double demand_sigma,double mean_lead,double lead_sigma,double z,double *out) {
    if(!out||!isfinite(mean_demand)||!isfinite(demand_sigma)||!isfinite(mean_lead)||!isfinite(lead_sigma)||!isfinite(z)||mean_demand<0||demand_sigma<0||mean_lead<0||lead_sigma<0||z<0)return 0;
    double v=z*hypot(demand_sigma*sqrt(mean_lead),mean_demand*lead_sigma);
    if(!isfinite(v))return 0;
    *out=v;return 1;
}
#endif /* MULIB_SAFETYSTOCK_EXT_H */
