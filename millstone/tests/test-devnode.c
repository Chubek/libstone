#include "mulib-devnode.h"
#include <assert.h>
int main(void) {
assert(mulib_devnode("dev/console",0020600,5,1));assert(!mulib_devnode("../x",0020600,5,1));
return 0;
}
