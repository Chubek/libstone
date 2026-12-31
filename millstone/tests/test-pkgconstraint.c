#include "mulib-pkgconstraint.h"
#include <assert.h>
int main(void) {
assert(mulib_pkgconstraint("2","1","3",1,0));assert(!mulib_pkgconstraint("3","1","3",1,0));
return 0;
}
