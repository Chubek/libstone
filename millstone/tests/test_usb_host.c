#define MULIB_IMPL_USB
#define MULIB_IMPL_USB_HOST
#include "mulib-usb-host.h"
#include <assert.h>
int main(void){mulib_usb_host *h=NULL;assert(mulib_usb_host_open(&h,NULL,-1)==MULIB_USB_INVALID&&!h);assert(mulib_usb_host_open(&h,"/mulib-usb-device-does-not-exist-928321",-1)<0&&!h);mulib_usb_transport t=mulib_usb_host_transport(NULL);assert(!t.ctx&&!t.control);mulib_usb_host_close(NULL);return 0;}
