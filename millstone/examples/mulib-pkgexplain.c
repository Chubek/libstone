#include "mulib-pkgexplain.h"
#include <assert.h>
int main(void) {
size_t o[]={0},f[]={0,1},p[]={1},b;uint8_t s[]={1,0};assert(mulib_pkgexplain(o,f,p,1,1,s,2,&b)==2&&b==0);
return 0;
}
