#define MULIB_IMPL_USB_SERIAL
#include "mulib-usb-serial.h"
#include <stdio.h>
int main(int argc,char **argv){if(argc!=2){fprintf(stderr,"usage: %s SERIAL_PORT\n",argv[0]);return 2;}mulib_usb_serial *s=NULL;int rc=mulib_usb_serial_open(&s,argv[1],115200);if(rc){fprintf(stderr,"open status %d\n",rc);return 1;}char b[256];size_t n;rc=mulib_usb_serial_read(s,b,sizeof b,1000,&n);if(!rc)fwrite(b,1,n,stdout);else fprintf(stderr,"read status %d\n",rc);mulib_usb_serial_close(s);return rc!=0;}
