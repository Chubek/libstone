#define MULIB_IMPL_USB
#define MULIB_IMPL_USB_HOST
#include "mulib-usb-host.h"
#include <stdio.h>
int main(int argc,char **argv){if(argc!=2){fprintf(stderr,"usage: %s DEVICE_PATH\n",argv[0]);return 2;}mulib_usb_host *h=NULL;int rc=mulib_usb_host_open(&h,argv[1],-1);if(rc){fprintf(stderr,"open status %d\n",rc);return 1;}mulib_usb_transport t=mulib_usb_host_transport(h);uint8_t b[18];size_t n;mulib_usb_device d;rc=mulib_usb_get_descriptor(&t,1,0,0,b,sizeof b,1000,&n);if(!rc)rc=mulib_usb_device_parse(&d,b,n);if(!rc)printf("VID=%04x PID=%04x\n",(unsigned)d.vid,(unsigned)d.pid);else fprintf(stderr,"descriptor status %d\n",rc);mulib_usb_host_close(h);return rc!=0;}
