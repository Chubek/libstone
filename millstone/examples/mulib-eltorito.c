#include "mulib-eltorito.h"
#include <assert.h>
int main(void) {
unsigned char p[32]={1};p[30]=0x55;p[31]=0xaa;mulib_distro_putle(p+28,(uint16_t)(0u-1u-0xaa55u),2);assert(mulib_eltorito(p,32));
return 0;
}
