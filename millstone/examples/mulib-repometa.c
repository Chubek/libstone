#include "mulib-repometa.h"
#include <assert.h>
int main(void) {
assert(mulib_repometa(2,1,100,99));assert(!mulib_repometa(1,2,100,99));assert(!mulib_repometa(2,1,100,100));
return 0;
}
