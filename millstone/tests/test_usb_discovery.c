#define MULIB_IMPL_USB_DISCOVERY
#include "mulib-usb-discovery.h"
#include <assert.h>
static int visit(void *ctx,const char *path){int *calls=(int*)ctx;assert(path&&*path);++*calls;return 0;}
int main(void){mulib_usb_guid g;assert(!mulib_usb_guid_parse("{12345678-9abc-def0-1234-56789abcdef0}",&g));assert(g.a==0x12345678&&g.b==0x9abc&&g.c==0xdef0&&g.d[7]==0xf0);assert(mulib_usb_guid_parse("12345678-9abc-def0-1234-56789abcdefg",&g)<0);size_t n;int calls=0;assert(mulib_usb_discover(NULL,NULL,&calls,&n)==MULIB_USB_INVALID);
#if defined(__linux__)
int rc=mulib_usb_discover(NULL,visit,&calls,&n);assert(rc<=0&&n==(size_t)calls&&calls<=1);
#else
(void)visit;
#endif
return 0;}
