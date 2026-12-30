#define MULIB_IMPL_CANBUS
#include "mulib-canbus.h"
#include <assert.h>
int main(void) {
mulib_canbus_frame f={0x123,8,0,0,0,{0}};assert(mulib_canbus_matches(&f,0x120,0x7f0,0));f.length=9;assert(!mulib_canbus_valid(&f));
return 0;
}
