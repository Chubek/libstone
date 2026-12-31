#include "mulib-repotrust.h"
#include <assert.h>
int main(void) {
uint64_t t[]={1,2},s[]={1,1};assert(!mulib_repotrust(t,2,s,2,2,5,4));s[1]=2;assert(mulib_repotrust(t,2,s,2,2,5,4));
return 0;
}
