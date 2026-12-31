#include "mulib-fshardlink.h"
#include <assert.h>
int main(void) {
uint64_t d[]={1,1,2},i[]={5,5,5};uint32_t o[3];assert(mulib_fshardlink(d,i,3,o)&&o[0]==o[1]&&o[2]!=o[0]);
return 0;
}
