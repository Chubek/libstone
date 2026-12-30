#define MULIB_IMPL_TIMINGWHEEL
#include "mulib-timingwheel.h"
#include <assert.h>
int main(void) {
mulib_timingwheel_timer t[2]={{0}};uint64_t v;assert(mulib_timingwheel_insert(t,2,2,5)&&mulib_timingwheel_insert(t,2,1,5));assert(mulib_timingwheel_pop(t,2,5,&v)&&v==1);
return 0;
}
