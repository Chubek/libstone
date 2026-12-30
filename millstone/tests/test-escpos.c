#define MULIB_IMPL_ESCPOS
#include "mulib-escpos.h"
#include <assert.h>
int main(void) {
uint8_t o[16];size_t n;assert(mulib_escpos_receipt((const uint8_t*)"Hi",2,1,o,16,&n)&&n==8&&o[0]==27&&o[5]==29);
return 0;
}
