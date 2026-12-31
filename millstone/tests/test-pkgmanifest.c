#include "mulib-pkgmanifest.h"
#include <assert.h>
int main(void) {
mulib_fstree_node e={0};e.path="x";e.size=1;unsigned char d[32]={0};assert(mulib_pkgmanifest(&e,"x",1,d));assert(!mulib_pkgmanifest(&e,"x",2,d));
return 0;
}
