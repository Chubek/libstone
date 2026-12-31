#include "mulib-bootcheck.h"
#include <assert.h>
int main(void) {
unsigned char p[0x208]={0};p[0x1fe]=0x55;p[0x1ff]=0xaa;memcpy(p+0x202,"HdrS",4);p[0x207]=2;assert(mulib_bootcheck(p,sizeof p));
return 0;
}
