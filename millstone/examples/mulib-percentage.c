#define MULIB_IMPL_PERCENTAGE
#include "mulib-percentage.h"
#include <assert.h>
int main(void) {
uint32_t v;assert(mulib_percentage_floor(999,2000,&v)&&v==199);assert(!mulib_percentage_floor(1,10001,&v));
return 0;
}
