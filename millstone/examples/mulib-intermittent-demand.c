#define MULIB_IMPL_INTERMITTENT_DEMAND
#include "mulib-intermittent-demand.h"
#include <assert.h>
int main(void) {
mulib_intermittent_demand_state s={0,0,0,0};double a,b;assert(mulib_intermittent_demand_update(&s,0,.2,&a,&b)&&a==0);assert(mulib_intermittent_demand_update(&s,10,.2,&a,&b)&&a==5&&b==4.5);

mulib_intermittent_demand_tsb tsb={0,0,0};double f;
assert(mulib_intermittent_demand_tsb_update(&tsb,10,.5,.5,&f)&&f==10);
assert(mulib_intermittent_demand_tsb_update(&tsb,0,.5,.5,&f)&&f==5);

return 0;
}
