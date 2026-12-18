/* USB Mass Storage Bulk-Only Transport and SCSI read helpers. MIT. */
#ifndef MULIB_USB_MSD_H
#define MULIB_USB_MSD_H
#include "mulib-usb.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {mulib_usb_transport transport;uint32_t next_tag;uint8_t iface,in_ep,out_ep,lun;uint8_t recovery_required;} mulib_msd;
int mulib_msd_init(mulib_msd *m,const mulib_usb_transport *t,uint8_t iface,uint8_t in_ep,uint8_t out_ep,uint8_t lun);
int mulib_msd_cbw(uint8_t out[31],uint32_t tag,uint32_t length,int data_in,uint8_t lun,const uint8_t *cdb,size_t cdb_len);
int mulib_msd_csw(const uint8_t *p,size_t n,uint32_t tag,uint32_t requested,uint32_t *residue,uint8_t *status);
/* Synchronous BOT transaction. On transport/protocol failure recovery is required. */
int mulib_msd_command(mulib_msd *m,const uint8_t *cdb,size_t cdb_len,int data_in,void *data,size_t length,unsigned ms,size_t *actual);
int mulib_msd_recover(mulib_msd *m,unsigned ms);
int mulib_msd_max_lun(mulib_msd *m,uint8_t *lun,unsigned ms);
int mulib_msd_inquiry(mulib_msd *m,void *data,size_t n,unsigned ms,size_t *actual);
int mulib_msd_capacity10(mulib_msd *m,uint32_t *last_lba,uint32_t *block_size,unsigned ms);
int mulib_msd_read10(mulib_msd *m,uint32_t lba,uint16_t blocks,uint32_t block_size,void *data,size_t capacity,unsigned ms,size_t *actual);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_USB_MSD) && !defined(MULIB_USB_MSD_IMPLEMENTED)
#define MULIB_USB_MSD_IMPLEMENTED
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_msd_init(mulib_msd *m,const mulib_usb_transport *t,uint8_t iface,uint8_t in_ep,uint8_t out_ep,uint8_t lun){if(!m||!t||!t->transfer||!t->control||!(in_ep&128)||(out_ep&128)||!(in_ep&15)||!(out_ep&15)||(in_ep&0x70)||(out_ep&0x70)||lun>15)return MULIB_USB_INVALID;memset(m,0,sizeof *m);m->transport=*t;m->iface=iface;m->in_ep=in_ep;m->out_ep=out_ep;m->lun=lun;m->next_tag=1;return 0;}
int mulib_msd_cbw(uint8_t out[31],uint32_t tag,uint32_t length,int in,uint8_t lun,const uint8_t *cdb,size_t n){if(!out||!cdb||n<1||n>16||lun>15)return MULIB_USB_INVALID;memset(out,0,31);mulib_usb_put32(out,0x43425355);mulib_usb_put32(out+4,tag);mulib_usb_put32(out+8,length);out[12]=in?0x80:0;out[13]=lun;out[14]=(uint8_t)n;memcpy(out+15,cdb,n);return 0;}
int mulib_msd_csw(const uint8_t *p,size_t n,uint32_t tag,uint32_t requested,uint32_t *residue,uint8_t *status){if(!p||!residue||!status||n!=13||mulib_usb_le32(p)!=0x53425355||mulib_usb_le32(p+4)!=tag||mulib_usb_le32(p+8)>requested||p[12]>2)return MULIB_USB_PROTOCOL;*residue=mulib_usb_le32(p+8);*status=p[12];return 0;}
static int mulib_msd_bad_(mulib_msd *m,int rc){m->recovery_required=1;return rc?rc:MULIB_USB_PROTOCOL;}
int mulib_msd_command(mulib_msd *m,const uint8_t *cdb,size_t cn,int in,void *data,size_t n,unsigned ms,size_t *actual){if(actual)*actual=0;if(!m||!actual||!cdb||!cn||cn>16||n>UINT32_MAX||(n&&!data))return MULIB_USB_INVALID;if(m->recovery_required)return MULIB_USB_PROTOCOL;uint8_t cbw[31],csw[13];uint32_t tag=m->next_tag++;size_t got=0,datagot=0;int rc=mulib_msd_cbw(cbw,tag,(uint32_t)n,in,m->lun,cdb,cn);if(rc)return rc;rc=mulib_usb_transfer(&m->transport,m->out_ep,cbw,31,ms,&got);if(rc||got!=31)return mulib_msd_bad_(m,rc);if(n){uint8_t ep=in?m->in_ep:m->out_ep;rc=mulib_usb_transfer(&m->transport,ep,data,n,ms,&datagot);if(rc==MULIB_USB_STALL){rc=mulib_usb_clear_halt(&m->transport,ep);if(rc)return mulib_msd_bad_(m,rc);}else if(rc)return mulib_msd_bad_(m,rc);}rc=mulib_usb_transfer(&m->transport,m->in_ep,csw,13,ms,&got);if(rc==MULIB_USB_STALL){rc=mulib_usb_clear_halt(&m->transport,m->in_ep);if(rc)return mulib_msd_bad_(m,rc);rc=mulib_usb_transfer(&m->transport,m->in_ep,csw,13,ms,&got);}if(rc)return mulib_msd_bad_(m,rc);uint32_t residue;uint8_t status;rc=mulib_msd_csw(csw,got,tag,(uint32_t)n,&residue,&status);if(rc||status==2)return mulib_msd_bad_(m,rc);if(status==1)return MULIB_USB_COMMAND_FAILED;if(datagot<n-residue)return mulib_msd_bad_(m,MULIB_USB_PROTOCOL);*actual=n-residue;return 0;}
int mulib_msd_recover(mulib_msd *m,unsigned ms){if(!m)return MULIB_USB_INVALID;m->recovery_required=1;mulib_usb_setup s={0x21,0xff,0,m->iface,0};size_t got;int rc=mulib_usb_control(&m->transport,&s,NULL,0,ms,&got);if(rc)return rc;rc=mulib_usb_clear_halt(&m->transport,m->in_ep);if(rc)return rc;rc=mulib_usb_clear_halt(&m->transport,m->out_ep);if(!rc)m->recovery_required=0;return rc;}
int mulib_msd_max_lun(mulib_msd *m,uint8_t *lun,unsigned ms){if(!m||!lun)return MULIB_USB_INVALID;mulib_usb_setup s={0xa1,0xfe,0,m->iface,1};uint8_t b;size_t got;int rc=mulib_usb_control(&m->transport,&s,&b,1,ms,&got);if(rc==MULIB_USB_STALL){*lun=0;return 0;}if(rc)return rc;if(got!=1||b>15)return MULIB_USB_PROTOCOL;*lun=b;return 0;}
int mulib_msd_inquiry(mulib_msd *m,void *data,size_t n,unsigned ms,size_t *actual){if(n>255)return MULIB_USB_INVALID;uint8_t c[6]={0x12,0,0,0,(uint8_t)n,0};return mulib_msd_command(m,c,6,1,data,n,ms,actual);}
static uint32_t mulib_msd_be32_(const uint8_t *p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
int mulib_msd_capacity10(mulib_msd *m,uint32_t *last,uint32_t *size,unsigned ms){if(!last||!size)return MULIB_USB_INVALID;uint8_t c[10]={0x25,0,0,0,0,0,0,0,0,0},b[8];size_t got;int rc=mulib_msd_command(m,c,10,1,b,8,ms,&got);if(rc)return rc;if(got!=8||!mulib_msd_be32_(b+4))return MULIB_USB_PROTOCOL;*last=mulib_msd_be32_(b);*size=mulib_msd_be32_(b+4);return 0;}
int mulib_msd_read10(mulib_msd *m,uint32_t lba,uint16_t blocks,uint32_t bs,void *data,size_t cap,unsigned ms,size_t *actual){if(!bs||!blocks||(uint64_t)blocks*bs>cap||(uint64_t)blocks*bs>UINT32_MAX||(uint64_t)lba+blocks-1>UINT32_MAX)return MULIB_USB_INVALID;uint8_t c[10]={0x28,0,(uint8_t)(lba>>24),(uint8_t)(lba>>16),(uint8_t)(lba>>8),(uint8_t)lba,0,(uint8_t)(blocks>>8),(uint8_t)blocks,0};return mulib_msd_command(m,c,10,1,data,(size_t)blocks*bs,ms,actual);}
#ifdef __cplusplus
}
#endif
#endif
