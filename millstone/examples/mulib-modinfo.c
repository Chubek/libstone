#include "mulib-modinfo.h"
#include <assert.h>
int main(void) {
const unsigned char p[]="license=GPL\0alias=pci:x\0";mulib_distro_view v;assert(mulib_modinfo(p,sizeof p,"alias",0,&v)&&v.n==5);
return 0;
}
