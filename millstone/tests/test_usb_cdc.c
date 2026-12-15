#define MULIB_IMPL_USB
#define MULIB_IMPL_USB_CDC
#include "mulib-usb-cdc.h"
#include <assert.h>
#include <string.h>
static int ctl(void *ctx,const mulib_usb_setup *s,void *buf,unsigned ms,size_t *actual){(void)ctx;assert(s->index==2&&ms==7);uint8_t exp[]={0,0xc2,1,0,0,0,8};if(s->request==0x20){assert(s->type==0x21&&s->length==7&&!memcmp(buf,exp,7));}else if(s->request==0x21){assert(s->type==0xa1&&s->length==7);memcpy(buf,exp,7);}else{assert(s->request==0x22&&s->value==3&&s->length==0);}*actual=s->length;return 0;}
int main(void){mulib_usb_transport t={NULL,ctl,NULL,NULL};mulib_cdc_line l={115200,0,0,8},r;assert(!mulib_cdc_set_line(&t,2,&l,7));assert(!mulib_cdc_get_line(&t,2,&r,7)&&r.baud==115200&&r.bits==8);assert(!mulib_cdc_set_control(&t,2,1,1,7));uint8_t p[]={0xa1,0x20,0,0,2,0,2,0,3,0};uint16_t i,state;assert(!mulib_cdc_serial_state(p,10,&i,&state)&&i==2&&state==3);assert(mulib_cdc_serial_state(p,9,&i,&state)<0);return 0;}
