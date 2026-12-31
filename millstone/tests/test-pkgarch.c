#include "mulib-pkgarch.h"
#include <assert.h>
int main(void) {
assert(mulib_pkgarch("i686","noarch"));assert(!mulib_pkgarch("i686","x86_64"));
return 0;
}
