#define MULIB_IMPL_USB_DISCOVERY
#include "mulib-usb-discovery.h"
#include <stdio.h>
static int visit(void *ctx,const char *path){(void)ctx;puts(path);return 1;}
int main(int argc,char **argv){mulib_usb_guid g,*p=NULL;if(argc==2){if(mulib_usb_guid_parse(argv[1],&g))return 2;p=&g;}else if(argc!=1)return 2;size_t n;int rc=mulib_usb_discover(p,visit,NULL,&n);fprintf(stderr,"status=%d count=%zu\n",rc,n);return rc!=0;}
