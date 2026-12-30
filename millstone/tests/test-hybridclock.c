#define MULIB_IMPL_HYBRIDCLOCK
#include "mulib-hybridclock.h"
#include <assert.h>
int main(void) {
mulib_hybridclock_time t={10,0};assert(mulib_hybridclock_update(&t,(mulib_hybridclock_time){10,2},9)&&t.logical==3);assert(mulib_hybridclock_update(&t,(mulib_hybridclock_time){10,0},11)&&t.logical==0&&t.physical==11);
return 0;
}
