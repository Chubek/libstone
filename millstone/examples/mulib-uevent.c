#include "mulib-uevent.h"
#include <assert.h>
int main(void) {
const unsigned char p[]="addmulib_uevent/x\0ACTION=add\0";mulib_distro_view v;assert(mulib_uevent(p,sizeof p,"ACTION",&v)&&v.n==3);
return 0;
}
