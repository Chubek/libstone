#define MULIB_IMPL_BINPACK
#include "mulib-binpack.h"
#include <assert.h>
int main(void) {
uint32_t a[]={6,4,5,5},r[4];size_t b,k[4];assert(mulib_binpack_firstfit(a,4,10,r,4,&b,k)&&b==2);
return 0;
}
