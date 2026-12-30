#define MULIB_IMPL_NEWSVENDOR
#include "mulib-newsvendor.h"
#include <assert.h>
int main(void) {
uint32_t d[]={1,3,7,10},x;assert(mulib_newsvendor_choose(d,4,3,1,&x)&&x==7);
return 0;
}
