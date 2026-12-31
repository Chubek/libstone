#include "mulib-pax.h"
#include <assert.h>
int main(void) {
size_t n;mulib_distro_view k,v;assert(mulib_pax("9 path=x\n",9,&n,&k,&v)&&k.n==4&&v.n==1);
return 0;
}
