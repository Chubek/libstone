#include "mulib-toolchainprobe.h"
#include <assert.h>
int main(void) {
unsigned char p[20]={0x7f,'E','L','F',2,1};p[18]=62;assert(mulib_toolchainprobe(p,20,64,62));
return 0;
}
