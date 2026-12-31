#include "mulib-pkgcache.h"
#include <assert.h>
int main(void) {
unsigned char a[32]={0},b[32]={1};assert(mulib_pkgcache(a,a));assert(!mulib_pkgcache(a,b));
return 0;
}
