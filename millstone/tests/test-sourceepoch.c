#include "mulib-sourceepoch.h"
#include <assert.h>
int main(void) {
uint64_t e;assert(mulib_sourceepoch("123",&e)&&e==123);assert(!mulib_sourceepoch("-1",&e));
return 0;
}
