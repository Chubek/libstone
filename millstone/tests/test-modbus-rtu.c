#define MULIB_IMPL_MODBUS_RTU
#include "mulib-modbus-rtu.h"
#include <assert.h>
int main(void) {
uint8_t p[]={3,0,0,0,1},b[8];size_t n;assert(mulib_modbus_rtu_encode(1,p,5,b,8,&n)&&n==8&&b[6]==0x84&&b[7]==0x0a);assert(mulib_modbus_rtu_valid(b,n));b[2]^=1;assert(!mulib_modbus_rtu_valid(b,n));
return 0;
}
