#include "mulib-pkgdb.h"
#include <assert.h>
int main(void) {
mulib_pkgdb_entry a[1];size_t n=0;mulib_pkgdb_entry x={1,1,1};assert(mulib_pkgdb_set(a,&n,1,x));x.version=2;assert(mulib_pkgdb_set(a,&n,1,x)&&n==1&&a[0].version==2);
return 0;
}
