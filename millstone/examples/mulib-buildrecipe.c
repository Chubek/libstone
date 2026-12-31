#include "mulib-buildrecipe.h"
#include <assert.h>
int main(void) {
const char *o[]={"src","pkg"};mulib_distro_edge e={0,1};size_t a[2],b[2];assert(mulib_buildrecipe(o,2,&e,1,a,b)&&a[1]==1);
return 0;
}
