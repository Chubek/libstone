#include "mulib-pkgautodeps.h"
#include <assert.h>
int main(void) {
const char *n[]={"libc"},*s[]={"libc"};uint64_t o[]={7},r[1];size_t k;assert(mulib_pkgautodeps(n,1,s,o,1,r,&k)&&r[0]==7);
return 0;
}
