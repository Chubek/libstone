#include "mulib-ldcache.h"
#include <assert.h>
int main(void) {
assert(mulib_ldcache((const unsigned char*)"glibc-ld.so.cache",17)==2);
return 0;
}
