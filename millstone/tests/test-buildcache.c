#include "mulib-buildcache.h"
#include <assert.h>
int main(void) {
unsigned char a[32]={0},b[32]={1};assert(mulib_buildcache(a,a));assert(!mulib_buildcache(a,b));
return 0;
}
