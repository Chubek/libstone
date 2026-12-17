/* HID report layout and class requests. MIT. */
#ifndef MULIB_USB_HID_H
#define MULIB_USB_HID_H
#include "mulib-usb.h"
#ifdef __cplusplus
extern "C" {
#endif
enum { MULIB_HID_INPUT=1,MULIB_HID_OUTPUT=2,MULIB_HID_FEATURE=3 };
typedef struct { uint32_t bits[3][256]; uint8_t numbered; } mulib_hid_layout;
/* Parse short items and skip long items. Validate global stack and collections.
 * Layout counts payload bits, excluding the report ID prefix. */
int mulib_hid_parse(mulib_hid_layout *out,const uint8_t *p,size_t n);
size_t mulib_hid_report_size(const mulib_hid_layout *l,unsigned kind,uint8_t id);
int mulib_hid_read_bits(const uint8_t *p,size_t n,size_t offset,unsigned width,uint32_t *out);
int mulib_hid_write_bits(uint8_t *p,size_t n,size_t offset,unsigned width,uint32_t value);
int mulib_hid_get_report(const mulib_usb_transport *t,uint8_t iface,uint8_t kind,uint8_t id,void *buf,size_t n,unsigned ms,size_t *actual);
int mulib_hid_set_report(const mulib_usb_transport *t,uint8_t iface,uint8_t kind,uint8_t id,void *buf,size_t n,unsigned ms);
int mulib_hid_set_idle(const mulib_usb_transport *t,uint8_t iface,uint8_t id,uint8_t duration,unsigned ms);
int mulib_hid_set_protocol(const mulib_usb_transport *t,uint8_t iface,uint8_t protocol,unsigned ms);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_USB_HID) && !defined(MULIB_USB_HID_IMPLEMENTED)
#define MULIB_USB_HID_IMPLEMENTED
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_hid_parse(mulib_hid_layout *out,const uint8_t *p,size_t n){if(!out||(!p&&n))return MULIB_USB_INVALID;mulib_hid_layout l;memset(&l,0,sizeof l);struct hid_global {uint32_t size,count;uint8_t id;} g={0,0,0},stack[32];unsigned depth=0,collections=0;int unnumbered=0;for(size_t i=0;i<n;){uint8_t b=p[i++];if(b==0xfe){if(n-i<2)return MULIB_USB_PROTOCOL;size_t len=p[i];i+=2;if(len>n-i)return MULIB_USB_PROTOCOL;i+=len;continue;}unsigned len=b&3;if(len==3)len=4;if(len>n-i)return MULIB_USB_PROTOCOL;uint32_t v=0;for(unsigned j=0;j<len;j++)v|=(uint32_t)p[i+j]<<(8*j);i+=len;unsigned type=(b>>2)&3,tag=b>>4;if(type==1){switch(tag){case 7:g.size=v;break;case 8:if(len!=1||v==0||v>255||unnumbered)return MULIB_USB_PROTOCOL;g.id=(uint8_t)v;l.numbered=1;break;case 9:g.count=v;break;case 10:if(depth==32||len)return MULIB_USB_PROTOCOL;stack[depth++]=g;break;case 11:if(!depth||len)return MULIB_USB_PROTOCOL;g=stack[--depth];break;default:break;}}else if(type==0){if(tag==10){if(collections==UINT32_MAX||!len)return MULIB_USB_PROTOCOL;collections++;}else if(tag==12){if(!collections||len)return MULIB_USB_PROTOCOL;collections--;}else if(tag==8||tag==9||tag==11){if(!collections||!len||!g.size||!g.count||(!g.id&&l.numbered))return MULIB_USB_PROTOCOL;if(!g.id)unnumbered=1;unsigned kind=tag==8?0:tag==9?1:2;uint64_t bits=(uint64_t)g.size*g.count;if(bits>UINT32_MAX-l.bits[kind][g.id])return MULIB_USB_NOSPACE;l.bits[kind][g.id]+=(uint32_t)bits;}}}if(depth||collections)return MULIB_USB_PROTOCOL;*out=l;return 0;}
size_t mulib_hid_report_size(const mulib_hid_layout *l,unsigned kind,uint8_t id){if(!l||kind<1||kind>3||!!id!=!!l->numbered)return 0;uint32_t bits=l->bits[kind-1][id];return bits?(size_t)(bits/8+(bits%8!=0))+!!id:0;}
static int mulib_hid_bounds_(size_t n,size_t off,unsigned width){return width>0&&width<=32&&off<=SIZE_MAX-(width-1)&&((off+width-1)/8)<n;}
int mulib_hid_read_bits(const uint8_t *p,size_t n,size_t off,unsigned width,uint32_t *out){if(!p||!out||!mulib_hid_bounds_(n,off,width))return MULIB_USB_INVALID;uint32_t v=0;for(unsigned i=0;i<width;i++)v|=(uint32_t)((p[(off+i)/8]>>((off+i)%8))&1)<<i;*out=v;return 0;}
int mulib_hid_write_bits(uint8_t *p,size_t n,size_t off,unsigned width,uint32_t v){if(!p||!mulib_hid_bounds_(n,off,width)||(width<32&&(v>>width)))return MULIB_USB_INVALID;for(unsigned i=0;i<width;i++){uint8_t mask=(uint8_t)(1u<<((off+i)%8));uint8_t *b=p+(off+i)/8;*b=(uint8_t)((*b&~mask)|((v>>i&1)?mask:0));}return 0;}
static int mulib_hid_req_(const mulib_usb_transport *t,uint8_t iface,uint8_t type,uint8_t req,uint16_t value,void *buf,size_t n,unsigned ms,size_t *actual){if(n>65535)return MULIB_USB_INVALID;mulib_usb_setup s={type,req,value,iface,(uint16_t)n};return mulib_usb_control(t,&s,buf,n,ms,actual);}
int mulib_hid_get_report(const mulib_usb_transport *t,uint8_t iface,uint8_t kind,uint8_t id,void *buf,size_t n,unsigned ms,size_t *actual){if(kind<1||kind>3)return MULIB_USB_INVALID;return mulib_hid_req_(t,iface,0xa1,1,(uint16_t)((kind<<8)|id),buf,n,ms,actual);}
int mulib_hid_set_report(const mulib_usb_transport *t,uint8_t iface,uint8_t kind,uint8_t id,void *buf,size_t n,unsigned ms){if(kind<1||kind>3)return MULIB_USB_INVALID;size_t got;int rc=mulib_hid_req_(t,iface,0x21,9,(uint16_t)((kind<<8)|id),buf,n,ms,&got);return rc?rc:got==n?0:MULIB_USB_PROTOCOL;}
int mulib_hid_set_idle(const mulib_usb_transport *t,uint8_t iface,uint8_t id,uint8_t duration,unsigned ms){size_t got;return mulib_hid_req_(t,iface,0x21,10,(uint16_t)((duration<<8)|id),NULL,0,ms,&got);}
int mulib_hid_set_protocol(const mulib_usb_transport *t,uint8_t iface,uint8_t protocol,unsigned ms){if(protocol>1)return MULIB_USB_INVALID;size_t got;return mulib_hid_req_(t,iface,0x21,11,protocol,NULL,0,ms,&got);}
#ifdef __cplusplus
}
#endif
#endif
