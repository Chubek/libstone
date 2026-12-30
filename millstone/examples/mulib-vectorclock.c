#define MULIB_IMPL_VECTORCLOCK
#include "mulib-vectorclock.h"
#include <assert.h>
int main(void) {
uint64_t a[]={1,0},b[]={0,1};assert(mulib_vectorclock_compare(a,b,2)==mulib_vectorclock_CONCURRENT);mulib_vectorclock_merge(a,b,2);assert(mulib_vectorclock_compare(a,b,2)==mulib_vectorclock_AFTER);assert(mulib_vectorclock_tick(a,2,0)&&a[0]==2);
return 0;
}
