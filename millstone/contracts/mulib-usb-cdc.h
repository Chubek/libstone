/* USB CDC ACM control requests and notification codec. MIT. */
#ifndef MULIB_USB_CDC_H
#define MULIB_USB_CDC_H
#include "mulib-usb.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint32_t baud;uint8_t stop,parity,bits;} mulib_cdc_line;
int mulib_cdc_line_pack(uint8_t out[7],const mulib_cdc_line *l);
int mulib_cdc_line_unpack(mulib_cdc_line *l,const uint8_t *p,size_t n);
int mulib_cdc_set_line(const mulib_usb_transport *t,uint8_t iface,const mulib_cdc_line *l,unsigned ms);
int mulib_cdc_get_line(const mulib_usb_transport *t,uint8_t iface,mulib_cdc_line *l,unsigned ms);
int mulib_cdc_set_control(const mulib_usb_transport *t,uint8_t iface,int dtr,int rts,unsigned ms);
int mulib_cdc_send_break(const mulib_usb_transport *t,uint8_t iface,uint16_t duration,unsigned ms);
/* SERIAL_STATE notification; output state bits and communication interface. */
int mulib_cdc_serial_state(const uint8_t *p,size_t n,uint16_t *iface,uint16_t *state);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_USB_CDC) && !defined(MULIB_USB_CDC_IMPLEMENTED)
#define MULIB_USB_CDC_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
static int mulib_cdc_valid_(const mulib_cdc_line *l){return l&&l->baud&&l->stop<=2&&l->parity<=4&&(l->bits==5||l->bits==6||l->bits==7||l->bits==8||l->bits==16);}
int mulib_cdc_line_pack(uint8_t out[7],const mulib_cdc_line *l){if(!out||!mulib_cdc_valid_(l))return MULIB_USB_INVALID;mulib_usb_put32(out,l->baud);out[4]=l->stop;out[5]=l->parity;out[6]=l->bits;return 0;}
int mulib_cdc_line_unpack(mulib_cdc_line *l,const uint8_t *p,size_t n){if(!l||!p||n!=7)return MULIB_USB_INVALID;mulib_cdc_line a={mulib_usb_le32(p),p[4],p[5],p[6]};if(!mulib_cdc_valid_(&a))return MULIB_USB_PROTOCOL;*l=a;return 0;}
static int mulib_cdc_req_(const mulib_usb_transport *t,uint8_t iface,uint8_t type,uint8_t req,uint16_t value,void *p,uint16_t n,unsigned ms){mulib_usb_setup s={type,req,value,iface,n};size_t got;int rc=mulib_usb_control(t,&s,p,n,ms,&got);return rc?rc:got==n?0:MULIB_USB_PROTOCOL;}
int mulib_cdc_set_line(const mulib_usb_transport *t,uint8_t iface,const mulib_cdc_line *l,unsigned ms){uint8_t b[7];int rc=mulib_cdc_line_pack(b,l);return rc?rc:mulib_cdc_req_(t,iface,0x21,0x20,0,b,7,ms);}
int mulib_cdc_get_line(const mulib_usb_transport *t,uint8_t iface,mulib_cdc_line *l,unsigned ms){if(!l)return MULIB_USB_INVALID;uint8_t b[7];int rc=mulib_cdc_req_(t,iface,0xa1,0x21,0,b,7,ms);return rc?rc:mulib_cdc_line_unpack(l,b,7);}
int mulib_cdc_set_control(const mulib_usb_transport *t,uint8_t iface,int dtr,int rts,unsigned ms){return mulib_cdc_req_(t,iface,0x21,0x22,(uint16_t)((!!dtr)|((!!rts)<<1)),NULL,0,ms);}
int mulib_cdc_send_break(const mulib_usb_transport *t,uint8_t iface,uint16_t duration,unsigned ms){return mulib_cdc_req_(t,iface,0x21,0x23,duration,NULL,0,ms);}
int mulib_cdc_serial_state(const uint8_t *p,size_t n,uint16_t *iface,uint16_t *state){if(!p||!iface||!state||n!=10||p[0]!=0xa1||p[1]!=0x20||mulib_usb_le16(p+2)!=0||mulib_usb_le16(p+6)!=2)return MULIB_USB_PROTOCOL;*iface=mulib_usb_le16(p+4);*state=mulib_usb_le16(p+8);return 0;}
#ifdef __cplusplus
}
#endif
#endif
