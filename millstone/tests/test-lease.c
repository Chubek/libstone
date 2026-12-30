#define MULIB_IMPL_LEASE
#include "mulib-lease.h"
#include <assert.h>
int main(void) {
mulib_lease_state s={0,0,0};assert(mulib_lease_acquire(&s,1,10,5));assert(!mulib_lease_acquire(&s,2,14,5));assert(mulib_lease_acquire(&s,2,15,5)&&!mulib_lease_valid(&s,1,1,15));
return 0;
}
