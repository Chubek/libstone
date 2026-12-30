#define MULIB_IMPL_DEVICESTATE
#include "mulib-devicestate.h"
#include <assert.h>
int main(void) {
mulib_devicestate_state s={0};assert(mulib_devicestate_boot(&s,1,0)&&mulib_devicestate_observe(&s,1,1,5)&&mulib_devicestate_fresh(&s,6,1));assert(mulib_devicestate_boot(&s,2,7)&&!mulib_devicestate_observe(&s,1,2,8));
return 0;
}
