#define MULIB_IMPL_PACKAGING
#include "mulib-packaging.h"
#include <assert.h>
int main(void) {
uint64_t a,b;assert(mulib_packaging_expand(10,12,&a)&&a==120);assert(mulib_packaging_split(121,12,&a,&b)&&a==10&&b==1);
return 0;
}
