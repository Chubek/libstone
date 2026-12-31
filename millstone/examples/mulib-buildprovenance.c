#include "mulib-buildprovenance.h"
#include <assert.h>
int main(void) {
unsigned char d[32]={0};assert(!mulib_buildprovenance(0,0,d,1));
return 0;
}
