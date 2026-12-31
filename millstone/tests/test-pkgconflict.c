#include "mulib-pkgconflict.h"
#include <assert.h>
int main(void) {
mulib_distro_edge e={0,1};uint8_t s[]={1,1};size_t k;assert(mulib_pkgconflict(&e,1,s,2,&k)==2&&k==0);
return 0;
}
