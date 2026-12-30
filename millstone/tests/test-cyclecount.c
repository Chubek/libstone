#define MULIB_IMPL_CYCLECOUNT
#include "mulib-cyclecount.h"
#include <assert.h>
int main(void) {
mulib_cyclecount_location l[]={{1,5,1},{2,3,1}};size_t k;assert(mulib_cyclecount_choose(l,2,5,&k)&&k==1);
return 0;
}
