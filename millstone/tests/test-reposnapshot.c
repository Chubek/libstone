#include "mulib-reposnapshot.h"
#include <assert.h>
int main(void) {
assert(mulib_reposnapshot(2,1,100,99));assert(!mulib_reposnapshot(1,2,100,99));assert(!mulib_reposnapshot(2,1,100,100));
return 0;
}
