#include "mulib-pkgverify.h"
#include <assert.h>
int main(void) {
unsigned char a[32]={0},b[32]={1};assert(mulib_pkgverify(a,a));assert(!mulib_pkgverify(a,b));
return 0;
}
