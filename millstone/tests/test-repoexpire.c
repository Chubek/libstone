#include "mulib-repoexpire.h"
#include <assert.h>
int main(void) {
assert(mulib_repoexpire(2,1,100,99));assert(!mulib_repoexpire(1,2,100,99));assert(!mulib_repoexpire(2,1,100,100));
return 0;
}
