#include "mulib-pkgmeta.h"
#include <assert.h>
int main(void) {
assert(mulib_pkgmeta("busybox","1.37-1","i686"));assert(!mulib_pkgmeta("../bad","1","x"));
return 0;
}
