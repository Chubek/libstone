#include "mulib-patchapply.h"
#include <assert.h>
int main(void) {
unsigned char o[10];size_t n;assert(mulib_patchapply((const unsigned char*)"abc",3,1,(const unsigned char*)"b",1,(const unsigned char*)"XY",2,o,10,&n)&&n==4&&!memcmp(o,"aXYc",4));
return 0;
}
