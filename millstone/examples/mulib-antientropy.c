#define MULIB_IMPL_ANTIENTROPY
#include "mulib-antientropy.h"
#include <assert.h>
int main(void) {
uint8_t a[]={1,2,3,4},b[]={1,2,3,5};size_t o[2],n;assert(mulib_antientropy_diff(a,b,2,2,o,2,&n)&&n==1&&o[0]==1);
return 0;
}
