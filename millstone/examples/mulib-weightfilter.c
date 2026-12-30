#define MULIB_IMPL_WEIGHTFILTER
#include "mulib-weightfilter.h"
#include <assert.h>
int main(void) {
int32_t s[]={375,376,375},v;assert(mulib_weightfilter_stable(s,3,1,&v)&&v==375);assert(!mulib_weightfilter_stable(s,3,0,&v));
return 0;
}
