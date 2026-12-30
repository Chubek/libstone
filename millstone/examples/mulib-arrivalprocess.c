#define MULIB_IMPL_ARRIVALPROCESS
#include "mulib-arrivalprocess.h"
#include <assert.h>
int main(void) {
uint64_t a=7,b=7;double x,y;assert(mulib_arrivalprocess_next(&a,2,&x)&&mulib_arrivalprocess_next(&b,2,&y)&&x==y&&x>=0);
return 0;
}
