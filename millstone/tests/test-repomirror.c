#include "mulib-repomirror.h"
#include <assert.h>
int main(void) {
uint32_t f[]={1,0};uint64_t l[]={1,10};uint8_t a[]={1,1};size_t k;assert(mulib_repomirror(f,l,a,2,&k)&&k==1);
return 0;
}
