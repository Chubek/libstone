#include "mulib-elfabi.h"
#include <assert.h>
int main(void) {
unsigned char a[64]={0x7f,'E','L','F',2,1,1};a[18]=62;assert(mulib_elfabi(a,64,a,64));
return 0;
}
