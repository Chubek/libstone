#include "mulib-pkgtrigger.h"
#include <assert.h>
int main(void) {
uint64_t x[]={3,1,3,2};size_t n;assert(mulib_pkgtrigger(x,4,&n)&&n==3&&x[0]==1);
return 0;
}
