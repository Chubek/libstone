#define MULIB_IMPL_USB
#define MULIB_IMPL_USB_MSD
#include "mulib-usb-msd.h"
#include <stdio.h>
int main(void){uint8_t c[6]={0x12,0,0,0,36,0},b[31];if(mulib_msd_cbw(b,1,36,1,0,c,sizeof c))return 1;for(unsigned i=0;i<31;i++)printf("%02x ",(unsigned)b[i]);puts("");return 0;}
