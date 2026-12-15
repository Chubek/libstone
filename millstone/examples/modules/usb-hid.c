#define MULIB_IMPL_USB
#define MULIB_IMPL_USB_HID
#include "mulib-usb-hid.h"
#include <stdio.h>
int main(void){const uint8_t d[]={0x05,1,0x09,2,0xa1,1,0x75,8,0x95,3,0x81,2,0xc0};mulib_hid_layout l;if(mulib_hid_parse(&l,d,sizeof d))return 1;printf("input report bytes: %zu\n",mulib_hid_report_size(&l,MULIB_HID_INPUT,0));return 0;}
