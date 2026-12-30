#define MULIB_IMPL_VIRTUALCLOCK
#include "mulib-virtualclock.h"
#include <assert.h>
int main(void) {
uint64_t t=10;assert(mulib_virtualclock_advance(&t,5)&&t==15);assert(!mulib_virtualclock_seek(&t,14));
return 0;
}
