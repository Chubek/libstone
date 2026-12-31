#include "mulib-elfrunpath.h"
#include <assert.h>
int main(void) {
unsigned char p[64]={0x7f,'E','L','F',2,1,1};mulib_distro_view v;assert(!mulib_elfrunpath(p,sizeof p,0,&v));
return 0;
}
