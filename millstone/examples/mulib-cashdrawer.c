#define MULIB_IMPL_CASHDRAWER
#include "mulib-cashdrawer.h"
#include <assert.h>
int main(void) {
uint8_t b[5];assert(!mulib_cashdrawer_pulse(0,0,10,10,b));assert(mulib_cashdrawer_pulse(1,1,10,20,b)&&b[1]=='p'&&b[2]==1);
return 0;
}
