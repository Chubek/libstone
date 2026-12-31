#include "mulib-readiness.h"
#include <assert.h>
int main(void) {
assert(mulib_readiness(1,1,10,10,1));assert(!mulib_readiness(2,1,10,10,1));
return 0;
}
