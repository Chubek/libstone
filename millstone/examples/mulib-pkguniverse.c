#include "mulib-pkguniverse.h"
#include <assert.h>
int main(void) {
const char *a[]={"x","x"},*v[]={"1","2"},*arch[]={"i686","noarch"};size_t k;assert(mulib_pkguniverse("x","i686",a,v,arch,2,&k)&&k==1);
return 0;
}
