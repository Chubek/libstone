#define MULIB_IMPL_VRP
#include "mulib-vrp.h"
#include <assert.h>
int main(void) {
uint32_t d[]={6,4,3,7};size_t v[4],n;assert(mulib_vrp_partition(d,4,10,v,&n)&&n==2&&v[2]==1);
return 0;
}
