#define MULIB_IMPL_USB
#define MULIB_IMPL_USB_HID
#include "mulib-usb-hid.h"
#include <assert.h>
int main(void){const uint8_t d[]={0x05,1,0x09,2,0xa1,1,0x85,7,0x75,8,0x95,3,0x81,2,0xa4,0x75,1,0x95,5,0x91,2,0xb4,0xb1,2,0xc0};mulib_hid_layout l;assert(!mulib_hid_parse(&l,d,sizeof d));assert(mulib_hid_report_size(&l,1,7)==4);assert(mulib_hid_report_size(&l,2,7)==2);assert(mulib_hid_report_size(&l,3,7)==4);assert(!mulib_hid_report_size(&l,1,0));assert(mulib_hid_parse(&l,d,sizeof d-1)<0);uint8_t b[5]={0};uint32_t val;for(unsigned i=1;i<=32;i++){uint32_t x=UINT32_MAX>>(32-i);assert(!mulib_hid_write_bits(b,5,3,i,x));assert(!mulib_hid_read_bits(b,5,3,i,&val)&&val==x);}assert(mulib_hid_write_bits(b,5,39,2,1)<0);return 0;}
