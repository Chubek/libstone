#define MULIB_IMPL_USB
#define MULIB_IMPL_USB_CDC
#include "mulib-usb-cdc.h"
#include <stdio.h>
int main(void){mulib_cdc_line l={115200,0,0,8};uint8_t p[7];if(mulib_cdc_line_pack(p,&l))return 1;for(unsigned i=0;i<7;i++)printf("%02x ",(unsigned)p[i]);puts("");return 0;}
