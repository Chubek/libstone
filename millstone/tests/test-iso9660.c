#include "mulib-iso9660.h"
#include <assert.h>
int main(void) {
unsigned char p[32774]={0};memcpy(p+32769,"CD001",5);assert(mulib_iso9660(p,sizeof p));assert(!mulib_iso9660(p,sizeof p-1));
return 0;
}
