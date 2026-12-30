#define MULIB_IMPL_DEMAND_SEASONALITY
#include "mulib-demand-seasonality.h"
#include <assert.h>
int main(void) {
double x[]={1,3,1,3},f[2];assert(mulib_demand_seasonality_factors(x,4,2,f)&&f[0]==.5&&f[1]==1.5);
return 0;
}
