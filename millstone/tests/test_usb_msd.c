#define MULIB_IMPL_USB
#define MULIB_IMPL_USB_MSD
#include "mulib-usb-msd.h"
#include <assert.h>
typedef struct {int phase,fail,clears;uint32_t tag,len;} fixture;
static int control(void *c,const mulib_usb_setup *s,void *b,unsigned ms,size_t *got){fixture *f=(fixture*)c;(void)ms;if(s->request==0xff){f->phase=0;f->fail=0;*got=0;return 0;}assert(s->request==0xfe&&s->length==1);*(uint8_t*)b=2;*got=1;return 0;}
static int clear(void *c,uint8_t e){fixture *f=(fixture*)c;assert(e==0x81||e==2);f->clears++;return 0;}
static int transfer(void *c,uint8_t ep,void *b,size_t n,unsigned ms,size_t *got){fixture *f=(fixture*)c;uint8_t *p=(uint8_t*)b;(void)ms;if(f->phase==0){assert(ep==2&&n==31&&mulib_usb_le32(p)==0x43425355&&p[15]==0x25);f->tag=mulib_usb_le32(p+4);f->len=mulib_usb_le32(p+8);f->phase++;}else if(f->phase==1){assert(ep==0x81&&n==8);const uint8_t cap[]={0,0,0,99,0,0,2,0};memcpy(p,cap,8);f->phase++;}else{assert(ep==0x81&&n==13);mulib_usb_put32(p,0x53425355);mulib_usb_put32(p+4,f->tag+(uint32_t)f->fail);mulib_usb_put32(p+8,0);p[12]=0;f->phase=0;}*got=n;return 0;}
int main(void){fixture f={0,0,0,0,0};mulib_usb_transport t={&f,control,transfer,clear};mulib_msd m;assert(!mulib_msd_init(&m,&t,0,0x81,2,0));uint8_t lun;assert(!mulib_msd_max_lun(&m,&lun,1)&&lun==2);uint32_t last,bs;assert(!mulib_msd_capacity10(&m,&last,&bs,1)&&last==99&&bs==512);f.fail=1;assert(mulib_msd_capacity10(&m,&last,&bs,1)==MULIB_USB_PROTOCOL&&m.recovery_required);assert(mulib_msd_capacity10(&m,&last,&bs,1)==MULIB_USB_PROTOCOL);assert(!mulib_msd_recover(&m,1)&&f.clears==2&&!m.recovery_required);assert(!mulib_msd_capacity10(&m,&last,&bs,1));return 0;}
