#define MULIB_IMPL_UNITCONVERT
#include "mulib-unitconvert.h"
#include <assert.h>
int main(void) {
uint32_t o;assert(mulib_unitconvert_exact(10,12,1,&o)&&o==120);assert(!mulib_unitconvert_exact(1,1,3,&o));
return 0;
}
