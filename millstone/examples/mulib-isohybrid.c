#include "mulib-isohybrid.h"
#include <assert.h>
int main(void) {
unsigned char p[32774]={0};p[510]=0x55;p[511]=0xaa;memcpy(p+32769,"CD001",5);assert(mulib_isohybrid(p,sizeof p));
return 0;
}
