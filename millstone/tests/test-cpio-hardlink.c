#include "mulib-cpio-hardlink.h"
#include <assert.h>
int main(void) {
uint64_t d[]={1,1,2},i[]={7,7,7};uint32_t z[]={5,5,3};uint8_t p[3];assert(mulib_cpio_hardlink(d,i,z,3,p)&&p[0]&&!p[1]&&p[2]);
return 0;
}
