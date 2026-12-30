#define MULIB_IMPL_WATCHDOG
#include "mulib-watchdog.h"
#include <assert.h>
int main(void) {
mulib_watchdog_state s={0,10,0};assert(mulib_watchdog_kick(&s,100));assert(!mulib_watchdog_expired(&s,109));assert(mulib_watchdog_expired(&s,110));
return 0;
}
