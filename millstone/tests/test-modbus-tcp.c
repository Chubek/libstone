#define MULIB_IMPL_MODBUS_TCP
#include "mulib-modbus-tcp.h"
#include <assert.h>
int main(void) {
uint8_t p[]={3,0},b[9];size_t n;mulib_modbus_tcp_frame f={42,1,p,2},o;assert(mulib_modbus_tcp_encode(f,b,9,&n)&&mulib_modbus_tcp_decode(b,n,&o)&&o.transaction==42&&o.pdu[0]==3);
return 0;
}
