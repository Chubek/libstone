/* Portable USB host protocol primitives. Define MULIB_IMPL_USB once. MIT. */
#ifndef MULIB_USB_H
#define MULIB_USB_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum { MULIB_USB_OK=0, MULIB_USB_INVALID=-1, MULIB_USB_IO=-2,
 MULIB_USB_TIMEOUT=-3, MULIB_USB_STALL=-4, MULIB_USB_UNSUPPORTED=-5,
 MULIB_USB_BUSY=-6, MULIB_USB_ACCESS=-7, MULIB_USB_GONE=-8,
 MULIB_USB_PROTOCOL=-9, MULIB_USB_NOSPACE=-10, MULIB_USB_COMMAND_FAILED=-11 } mulib_usb_status;
typedef struct { uint8_t type, request; uint16_t value,index,length; } mulib_usb_setup;
typedef struct { const uint8_t *data; size_t length; uint8_t type; } mulib_usb_descriptor;
typedef struct { const uint8_t *data; size_t length, offset; } mulib_usb_iterator;
typedef struct { uint16_t usb,vid,pid,release; uint8_t cls,subclass,protocol,packet0,manufacturer,product,serial,configurations; } mulib_usb_device;
typedef struct { uint8_t number,alternate,endpoints,cls,subclass,protocol,string_index; } mulib_usb_interface;
typedef struct { uint8_t address,attributes,interval; uint16_t max_packet; } mulib_usb_endpoint;
uint16_t mulib_usb_le16(const uint8_t *p);
uint32_t mulib_usb_le32(const uint8_t *p);
void mulib_usb_put16(uint8_t *p,uint16_t v);
void mulib_usb_put32(uint8_t *p,uint32_t v);
void mulib_usb_setup_pack(uint8_t out[8],const mulib_usb_setup *s);
int mulib_usb_setup_unpack(mulib_usb_setup *s,const uint8_t *p,size_t n);
/* Returns 1 descriptor, 0 end, negative malformed. Views borrow input. */
int mulib_usb_next(mulib_usb_iterator *it,mulib_usb_descriptor *d);
int mulib_usb_config(mulib_usb_iterator *it,const uint8_t *p,size_t n);
int mulib_usb_device_parse(mulib_usb_device *d,const uint8_t *p,size_t n);
int mulib_usb_interface_parse(mulib_usb_interface *i,const mulib_usb_descriptor *d);
int mulib_usb_endpoint_parse(mulib_usb_endpoint *e,const mulib_usb_descriptor *d);
/* UTF-16LE USB string descriptor to UTF-8. Output includes NUL, length excludes it. */
int mulib_usb_string(const uint8_t *p,size_t n,char *out,size_t cap,size_t *written);
/* All callbacks return status and set actual count on success. Caller serializes access. */
typedef struct {
 void *ctx;
 int (*control)(void *,const mulib_usb_setup *,void *,unsigned,size_t *);
 int (*transfer)(void *,uint8_t,void *,size_t,unsigned,size_t *);
 int (*clear_halt)(void *,uint8_t);
} mulib_usb_transport;
int mulib_usb_control(const mulib_usb_transport *t,const mulib_usb_setup *s,void *buf,size_t cap,unsigned timeout,size_t *actual);
int mulib_usb_transfer(const mulib_usb_transport *t,uint8_t ep,void *buf,size_t n,unsigned timeout,size_t *actual);
int mulib_usb_clear_halt(const mulib_usb_transport *t,uint8_t ep);
int mulib_usb_get_descriptor(const mulib_usb_transport *t,uint8_t type,uint8_t idx,uint16_t lang,void *buf,size_t n,unsigned timeout,size_t *actual);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_USB) && !defined(MULIB_USB_IMPLEMENTED)
#define MULIB_USB_IMPLEMENTED
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
uint16_t mulib_usb_le16(const uint8_t *p){return (uint16_t)(p[0]|((uint16_t)p[1]<<8));}
uint32_t mulib_usb_le32(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
void mulib_usb_put16(uint8_t *p,uint16_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);}
void mulib_usb_put32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(8*i));}
void mulib_usb_setup_pack(uint8_t out[8],const mulib_usb_setup *s){out[0]=s->type;out[1]=s->request;mulib_usb_put16(out+2,s->value);mulib_usb_put16(out+4,s->index);mulib_usb_put16(out+6,s->length);}
int mulib_usb_setup_unpack(mulib_usb_setup *s,const uint8_t *p,size_t n){if(!s||!p||n!=8)return MULIB_USB_INVALID;s->type=p[0];s->request=p[1];s->value=mulib_usb_le16(p+2);s->index=mulib_usb_le16(p+4);s->length=mulib_usb_le16(p+6);return 0;}
int mulib_usb_next(mulib_usb_iterator *it,mulib_usb_descriptor *d){if(!it||!d||it->offset>it->length||(!it->data&&it->length))return MULIB_USB_INVALID;if(it->offset==it->length)return 0;size_t left=it->length-it->offset;const uint8_t *p=it->data+it->offset;if(left<2||p[0]<2||p[0]>left)return MULIB_USB_PROTOCOL;d->data=p;d->length=p[0];d->type=p[1];it->offset+=p[0];return 1;}
int mulib_usb_config(mulib_usb_iterator *it,const uint8_t *p,size_t n){if(!it||!p||n<9||p[0]!=9||p[1]!=2)return MULIB_USB_INVALID;size_t total=mulib_usb_le16(p+2);if(total<9||total>n)return MULIB_USB_PROTOCOL;mulib_usb_iterator check={p,total,0};mulib_usb_descriptor d;int rc;while((rc=mulib_usb_next(&check,&d))>0){}if(rc<0)return rc;it->data=p;it->length=total;it->offset=0;return 0;}
int mulib_usb_device_parse(mulib_usb_device *d,const uint8_t *p,size_t n){if(!d||!p||n<18||p[0]!=18||p[1]!=1)return MULIB_USB_INVALID;d->usb=mulib_usb_le16(p+2);d->cls=p[4];d->subclass=p[5];d->protocol=p[6];d->packet0=p[7];d->vid=mulib_usb_le16(p+8);d->pid=mulib_usb_le16(p+10);d->release=mulib_usb_le16(p+12);d->manufacturer=p[14];d->product=p[15];d->serial=p[16];d->configurations=p[17];return 0;}
int mulib_usb_interface_parse(mulib_usb_interface *i,const mulib_usb_descriptor *d){if(!i||!d||!d->data||d->type!=4||d->length<9)return MULIB_USB_INVALID;const uint8_t *p=d->data;i->number=p[2];i->alternate=p[3];i->endpoints=p[4];i->cls=p[5];i->subclass=p[6];i->protocol=p[7];i->string_index=p[8];return 0;}
static int mulib_usb_ep_valid_(uint8_t e){return (e&15)!=0 && (e&0x70)==0;}
int mulib_usb_endpoint_parse(mulib_usb_endpoint *e,const mulib_usb_descriptor *d){if(!e||!d||!d->data||d->type!=5||d->length<7||!mulib_usb_ep_valid_(d->data[2]))return MULIB_USB_INVALID;const uint8_t *p=d->data;e->address=p[2];e->attributes=p[3];e->max_packet=mulib_usb_le16(p+4);e->interval=p[6];return 0;}
int mulib_usb_string(const uint8_t *p,size_t n,char *out,size_t cap,size_t *written){if(!p||n<2||p[1]!=3||p[0]<2||p[0]>n||(p[0]&1)||!out||!written)return MULIB_USB_INVALID;char tmp[384];size_t k=0;for(size_t i=2;i<p[0];i+=2){uint32_t cp=mulib_usb_le16(p+i);if(cp>=0xd800&&cp<=0xdbff){if(i+3>=p[0])return MULIB_USB_PROTOCOL;uint32_t low=mulib_usb_le16(p+i+2);if(low<0xdc00||low>0xdfff)return MULIB_USB_PROTOCOL;cp=0x10000+((cp-0xd800)<<10)+(low-0xdc00);i+=2;}else if(cp>=0xdc00&&cp<=0xdfff)return MULIB_USB_PROTOCOL;if(cp<128)tmp[k++]=(char)cp;else if(cp<2048){tmp[k++]=(char)(0xc0|(cp>>6));tmp[k++]=(char)(0x80|(cp&63));}else if(cp<65536){tmp[k++]=(char)(0xe0|(cp>>12));tmp[k++]=(char)(0x80|((cp>>6)&63));tmp[k++]=(char)(0x80|(cp&63));}else{tmp[k++]=(char)(0xf0|(cp>>18));tmp[k++]=(char)(0x80|((cp>>12)&63));tmp[k++]=(char)(0x80|((cp>>6)&63));tmp[k++]=(char)(0x80|(cp&63));}}if(cap<=k)return MULIB_USB_NOSPACE;memcpy(out,tmp,k);out[k]=0;*written=k;return 0;}
int mulib_usb_control(const mulib_usb_transport *t,const mulib_usb_setup *s,void *buf,size_t cap,unsigned timeout,size_t *actual){if(actual)*actual=0;if(!t||!s||!actual||s->length>cap||(s->length&&!buf))return MULIB_USB_INVALID;if(!t->control)return MULIB_USB_UNSUPPORTED;size_t got=0;int rc=t->control(t->ctx,s,buf,timeout,&got);if(rc)return rc;if(got>s->length)return MULIB_USB_PROTOCOL;*actual=got;return 0;}
int mulib_usb_transfer(const mulib_usb_transport *t,uint8_t ep,void *buf,size_t n,unsigned timeout,size_t *actual){if(actual)*actual=0;if(!t||!actual||!mulib_usb_ep_valid_(ep)||(n&&!buf))return MULIB_USB_INVALID;if(!t->transfer)return MULIB_USB_UNSUPPORTED;size_t got=0;int rc=t->transfer(t->ctx,ep,buf,n,timeout,&got);if(rc)return rc;if(got>n)return MULIB_USB_PROTOCOL;*actual=got;return 0;}
int mulib_usb_clear_halt(const mulib_usb_transport *t,uint8_t ep){if(!t||!mulib_usb_ep_valid_(ep))return MULIB_USB_INVALID;return t->clear_halt?t->clear_halt(t->ctx,ep):MULIB_USB_UNSUPPORTED;}
int mulib_usb_get_descriptor(const mulib_usb_transport *t,uint8_t type,uint8_t idx,uint16_t lang,void *buf,size_t n,unsigned timeout,size_t *actual){if(n>65535)return MULIB_USB_INVALID;mulib_usb_setup s={0x80,6,(uint16_t)(((uint16_t)type<<8)|idx),lang,(uint16_t)n};return mulib_usb_control(t,&s,buf,n,timeout,actual);}
#ifdef __cplusplus
}
#endif
#endif
