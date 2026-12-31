#include "mulib-qcow2.h"
#include <assert.h>
int main(void) {
unsigned char p[4]={0};memcpy(p+0,"QFI\xfb",4);assert(mulib_qcow2(p,sizeof p));assert(!mulib_qcow2(p,sizeof p-1));
return 0;
}
