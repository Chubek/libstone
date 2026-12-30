#define MULIB_IMPL_SHELFLIFE
#include "mulib-shelflife.h"
#include <assert.h>
int main(void) {
uint64_t v;assert(mulib_shelflife_remaining(20,15,&v)==1&&v==5);assert(mulib_shelflife_remaining(20,20,&v)==2&&v==0);
return 0;
}
