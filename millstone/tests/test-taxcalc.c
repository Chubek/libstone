#define MULIB_IMPL_TAXCALC
#include "mulib-taxcalc.h"
#include <assert.h>
int main(void) {
uint32_t n,t,g;assert(mulib_taxcalc_split(120,2000,1,&n,&t,&g)&&n==100&&t==20&&g==120);assert(mulib_taxcalc_split(100,2000,0,&n,&t,&g)&&g==120);
return 0;
}
