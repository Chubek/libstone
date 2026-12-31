#include "mulib-pkgversion.h"
#include <assert.h>
int main(void) {
assert(mulib_pkgversion_compare(0,"1.10-1",0,"1.2-9")>0);assert(mulib_pkgversion_compare(1,"1",0,"9")>0);assert(mulib_pkgversion_compare(0,"1~rc",0,"1")<0);
return 0;
}
