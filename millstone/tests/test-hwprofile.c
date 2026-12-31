#include "mulib-hwprofile.h"
#include <assert.h>
int main(void) {
unsigned a[]={3,62};uint64_t r[]={1,2};size_t k;assert(mulib_hwprofile(62,a,r,2,2,&k)&&k==1);
return 0;
}
