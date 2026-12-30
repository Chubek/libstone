#define MULIB_IMPL_RS485
#include "mulib-rs485.h"
#include <assert.h>
int main(void) {
mulib_rs485_state s={mulib_rs485_RX,0};assert(mulib_rs485_start(&s)&&mulib_rs485_drained(&s,10,3));assert(!mulib_rs485_poll(&s,12));assert(mulib_rs485_poll(&s,13));
return 0;
}
