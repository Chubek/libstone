#include "mulib-targettriple.h"
#include <assert.h>
int main(void) {
mulib_distro_view v[3];assert(mulib_targettriple("x86_64-pc-linux-gnu",v)&&v[0].n==6&&v[2].n==9);
return 0;
}
