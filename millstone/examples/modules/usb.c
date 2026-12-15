#define MULIB_IMPL_USB
#include "mulib-usb.h"
#include <stdio.h>
int main(void){mulib_usb_setup s={0x80,6,0x0100,0,18};uint8_t b[8];mulib_usb_setup_pack(b,&s);for(unsigned i=0;i<8;i++)printf("%02x ",(unsigned)b[i]);puts("");return 0;}
