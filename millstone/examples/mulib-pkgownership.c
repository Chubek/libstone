#include "mulib-pkgownership.h"
#include <assert.h>
int main(void) {
const char *p[]={"bin/x","bin/x"};uint64_t a[]={1,2},o;assert(mulib_pkgownership(p,a,2,"bin/x",&o)==2);
return 0;
}
