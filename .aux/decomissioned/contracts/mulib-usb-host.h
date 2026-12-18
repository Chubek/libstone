/* Native synchronous USB host transport: Linux usbfs and Win32 WinUSB. MIT. */
#ifndef MULIB_USB_HOST_H
#define MULIB_USB_HOST_H
#include "mulib-usb.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_usb_host mulib_usb_host;
/* UTF-8 native device path; associated_index=-1 selects first interface on Windows.
 * Linux requires -1; claim interface explicitly. On failure *out is NULL. */
int mulib_usb_host_open(mulib_usb_host **out,const char *path,int associated_index);
void mulib_usb_host_close(mulib_usb_host *h);
int mulib_usb_host_claim(mulib_usb_host *h,uint8_t interface_number);
int mulib_usb_host_release(mulib_usb_host *h,uint8_t interface_number);
int mulib_usb_host_alt(mulib_usb_host *h,uint8_t interface_number,uint8_t alt);
mulib_usb_transport mulib_usb_host_transport(mulib_usb_host *h);
/* Native errno/GetLastError of last failing OS call; diagnostic only. */
unsigned long mulib_usb_host_error(const mulib_usb_host *h);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_USB_HOST) && !defined(MULIB_USB_HOST_IMPLEMENTED)
#define MULIB_USB_HOST_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#if defined(__linux__)
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/usbdevice_fs.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winusb.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
struct mulib_usb_host {
 unsigned long error;
 int claimed;
#if defined(__linux__)
 int fd;
#elif defined(_WIN32)
 HANDLE file; HMODULE dll; WINUSB_INTERFACE_HANDLE base,iface; uint8_t number;
 BOOL (WINAPI *init)(HANDLE,PWINUSB_INTERFACE_HANDLE);
 BOOL (WINAPI *free_iface)(WINUSB_INTERFACE_HANDLE);
 BOOL (WINAPI *associated)(WINUSB_INTERFACE_HANDLE,UCHAR,PWINUSB_INTERFACE_HANDLE);
 BOOL (WINAPI *query)(WINUSB_INTERFACE_HANDLE,UCHAR,PUSB_INTERFACE_DESCRIPTOR);
 BOOL (WINAPI *alt)(WINUSB_INTERFACE_HANDLE,UCHAR);
 BOOL (WINAPI *control)(WINUSB_INTERFACE_HANDLE,WINUSB_SETUP_PACKET,PUCHAR,ULONG,PULONG,LPOVERLAPPED);
 BOOL (WINAPI *read)(WINUSB_INTERFACE_HANDLE,UCHAR,PUCHAR,ULONG,PULONG,LPOVERLAPPED);
 BOOL (WINAPI *write)(WINUSB_INTERFACE_HANDLE,UCHAR,PUCHAR,ULONG,PULONG,LPOVERLAPPED);
 BOOL (WINAPI *reset)(WINUSB_INTERFACE_HANDLE,UCHAR);
 BOOL (WINAPI *result)(WINUSB_INTERFACE_HANDLE,LPOVERLAPPED,LPDWORD,BOOL);
#endif
};
#if defined(__linux__)
static int mulib_usbh_errno_(mulib_usb_host *h){int e=errno;h->error=(unsigned long)e;switch(e){case ETIMEDOUT:return MULIB_USB_TIMEOUT;case EPIPE:return MULIB_USB_STALL;case EBUSY:return MULIB_USB_BUSY;case EACCES:case EPERM:return MULIB_USB_ACCESS;case ENODEV:case ENOENT:case ESHUTDOWN:return MULIB_USB_GONE;case ENOTTY:case EOPNOTSUPP:return MULIB_USB_UNSUPPORTED;default:return MULIB_USB_IO;}}
static int mulib_usbh_ctl_(void *ctx,const mulib_usb_setup *s,void *buf,unsigned ms,size_t *actual){mulib_usb_host *h=(mulib_usb_host*)ctx;struct usbdevfs_ctrltransfer q;memset(&q,0,sizeof q);q.bRequestType=s->type;q.bRequest=s->request;q.wValue=s->value;q.wIndex=s->index;q.wLength=s->length;q.timeout=ms;q.data=buf;int r=ioctl(h->fd,USBDEVFS_CONTROL,&q);if(r<0)return mulib_usbh_errno_(h);*actual=(size_t)r;return 0;}
static int mulib_usbh_xfer_(void *ctx,uint8_t ep,void *buf,size_t n,unsigned ms,size_t *actual){mulib_usb_host *h=(mulib_usb_host*)ctx;if(n>INT_MAX)return MULIB_USB_INVALID;if(h->claimed<0)return MULIB_USB_ACCESS;struct usbdevfs_bulktransfer q;memset(&q,0,sizeof q);q.ep=ep;q.len=(unsigned)n;q.timeout=ms;q.data=buf;int r=ioctl(h->fd,USBDEVFS_BULK,&q);if(r<0)return mulib_usbh_errno_(h);*actual=(size_t)r;return 0;}
static int mulib_usbh_clear_(void *ctx,uint8_t ep){mulib_usb_host *h=(mulib_usb_host*)ctx;unsigned e=ep;return ioctl(h->fd,USBDEVFS_CLEAR_HALT,&e)<0?mulib_usbh_errno_(h):0;}
#elif defined(_WIN32)
static int mulib_usbh_winerr_(mulib_usb_host *h,DWORD e){h->error=e;switch(e){case ERROR_SEM_TIMEOUT:case ERROR_TIMEOUT:return MULIB_USB_TIMEOUT;case ERROR_ACCESS_DENIED:return MULIB_USB_ACCESS;case ERROR_SHARING_VIOLATION:case ERROR_BUSY:return MULIB_USB_BUSY;case ERROR_DEVICE_NOT_CONNECTED:case ERROR_FILE_NOT_FOUND:return MULIB_USB_GONE;case ERROR_NOT_SUPPORTED:return MULIB_USB_UNSUPPORTED;default:return MULIB_USB_IO;}}
/* Wait for completion even after cancellation, so stack OVERLAPPED and buffer remain valid. */
static int mulib_usbh_finish_(mulib_usb_host *h,OVERLAPPED *ov,BOOL ok,DWORD initial,unsigned ms,size_t *actual){DWORD got=0;int rc=0;if(ok){if(!h->result(h->iface,ov,&got,FALSE))rc=mulib_usbh_winerr_(h,GetLastError());else *actual=(size_t)got;}else if(initial!=ERROR_IO_PENDING)rc=mulib_usbh_winerr_(h,initial);else{DWORD wait=WaitForSingleObject(ov->hEvent,ms?ms:INFINITE);if(wait!=WAIT_OBJECT_0){DWORD err=wait==WAIT_TIMEOUT?ERROR_SEM_TIMEOUT:GetLastError();CancelIoEx(h->file,ov);h->result(h->iface,ov,&got,TRUE);rc=mulib_usbh_winerr_(h,err);}else if(!h->result(h->iface,ov,&got,FALSE))rc=mulib_usbh_winerr_(h,GetLastError());else *actual=(size_t)got;}CloseHandle(ov->hEvent);return rc;}
static int mulib_usbh_ctl_(void *ctx,const mulib_usb_setup *s,void *buf,unsigned ms,size_t *actual){mulib_usb_host *h=(mulib_usb_host*)ctx;OVERLAPPED ov;memset(&ov,0,sizeof ov);ov.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);if(!ov.hEvent)return mulib_usbh_winerr_(h,GetLastError());WINUSB_SETUP_PACKET q;q.RequestType=s->type;q.Request=s->request;q.Value=s->value;q.Index=s->index;q.Length=s->length;ULONG got=0;BOOL ok=h->control(h->iface,q,(PUCHAR)buf,s->length,&got,&ov);DWORD e=ok?0:GetLastError();return mulib_usbh_finish_(h,&ov,ok,e,ms,actual);}
static int mulib_usbh_xfer_(void *ctx,uint8_t ep,void *buf,size_t n,unsigned ms,size_t *actual){mulib_usb_host *h=(mulib_usb_host*)ctx;if(n>ULONG_MAX)return MULIB_USB_INVALID;if(h->claimed<0)return MULIB_USB_ACCESS;OVERLAPPED ov;memset(&ov,0,sizeof ov);ov.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);if(!ov.hEvent)return mulib_usbh_winerr_(h,GetLastError());ULONG got=0;BOOL ok=(ep&128)?h->read(h->iface,ep,(PUCHAR)buf,(ULONG)n,&got,&ov):h->write(h->iface,ep,(PUCHAR)buf,(ULONG)n,&got,&ov);DWORD e=ok?0:GetLastError();return mulib_usbh_finish_(h,&ov,ok,e,ms,actual);}
static int mulib_usbh_clear_(void *ctx,uint8_t ep){mulib_usb_host *h=(mulib_usb_host*)ctx;return h->reset(h->iface,ep)?0:mulib_usbh_winerr_(h,GetLastError());}
#endif
int mulib_usb_host_open(mulib_usb_host **out,const char *path,int idx){if(!out)return MULIB_USB_INVALID;*out=NULL;if(!path||!*path||idx< -1||idx>255)return MULIB_USB_INVALID;
#if defined(__linux__) || defined(_WIN32)
 mulib_usb_host *h=(mulib_usb_host*)calloc(1,sizeof *h);if(!h)return MULIB_USB_NOSPACE;h->claimed=-1;
#if defined(__linux__)
 if(idx!=-1){free(h);return MULIB_USB_INVALID;}int flags=O_RDWR;
#ifdef O_CLOEXEC
 flags|=O_CLOEXEC;
#endif
 h->fd=open(path,flags);if(h->fd<0){int rc=mulib_usbh_errno_(h);free(h);return rc;}if(fcntl(h->fd,F_SETFD,FD_CLOEXEC)<0){int rc=mulib_usbh_errno_(h);close(h->fd);free(h);return rc;}
#else
 h->file=INVALID_HANDLE_VALUE;int rc=MULIB_USB_IO;wchar_t *w=NULL;USB_INTERFACE_DESCRIPTOR desc;int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,NULL,0);if(count<=0){rc=MULIB_USB_INVALID;goto failed;}w=(wchar_t*)calloc((size_t)count,sizeof *w);if(!w){rc=MULIB_USB_NOSPACE;goto failed;}if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,w,count)){rc=MULIB_USB_INVALID;goto failed;}h->file=CreateFileW(w,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,NULL);free(w);w=NULL;if(h->file==INVALID_HANDLE_VALUE){rc=mulib_usbh_winerr_(h,GetLastError());goto failed;}
 h->dll=LoadLibraryExW(L"winusb.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);if(!h->dll){rc=MULIB_USB_UNSUPPORTED;goto failed;}
#define MULIB_USBH_LOAD(field,name) do{FARPROC p=GetProcAddress(h->dll,name);if(!p||sizeof p!=sizeof h->field){rc=MULIB_USB_UNSUPPORTED;goto failed;}memcpy(&h->field,&p,sizeof p);}while(0)
 MULIB_USBH_LOAD(init,"WinUsb_Initialize");MULIB_USBH_LOAD(free_iface,"WinUsb_Free");MULIB_USBH_LOAD(associated,"WinUsb_GetAssociatedInterface");MULIB_USBH_LOAD(query,"WinUsb_QueryInterfaceSettings");MULIB_USBH_LOAD(alt,"WinUsb_SetCurrentAlternateSetting");MULIB_USBH_LOAD(control,"WinUsb_ControlTransfer");MULIB_USBH_LOAD(read,"WinUsb_ReadPipe");MULIB_USBH_LOAD(write,"WinUsb_WritePipe");MULIB_USBH_LOAD(reset,"WinUsb_ResetPipe");MULIB_USBH_LOAD(result,"WinUsb_GetOverlappedResult");
#undef MULIB_USBH_LOAD
 if(!h->init(h->file,&h->base)){rc=mulib_usbh_winerr_(h,GetLastError());goto failed;}h->iface=h->base;if(idx>=0&&!h->associated(h->base,(UCHAR)idx,&h->iface)){h->iface=h->base;rc=mulib_usbh_winerr_(h,GetLastError());goto failed;}if(!h->query(h->iface,0,&desc)){rc=mulib_usbh_winerr_(h,GetLastError());goto failed;}h->number=desc.bInterfaceNumber;
#endif
 *out=h;return 0;
#if defined(_WIN32)
 failed:free(w);mulib_usb_host_close(h);return rc;
#endif
#else
 (void)idx;return MULIB_USB_UNSUPPORTED;
#endif
}
void mulib_usb_host_close(mulib_usb_host *h){if(!h)return;
#if defined(__linux__)
 close(h->fd);
#elif defined(_WIN32)
 if(h->iface&&h->iface!=h->base)h->free_iface(h->iface);
 if(h->base)h->free_iface(h->base);
 if(h->file!=INVALID_HANDLE_VALUE)CloseHandle(h->file);
 if(h->dll)FreeLibrary(h->dll);
#endif
 free(h);}
int mulib_usb_host_claim(mulib_usb_host *h,uint8_t num){if(!h)return MULIB_USB_INVALID;if(h->claimed==num)return 0;if(h->claimed>=0)return MULIB_USB_BUSY;
#if defined(__linux__)
 unsigned i=num;if(ioctl(h->fd,USBDEVFS_CLAIMINTERFACE,&i)<0)return mulib_usbh_errno_(h);
#elif defined(_WIN32)
 if(h->number!=num)return MULIB_USB_INVALID;
#else
 return MULIB_USB_UNSUPPORTED;
#endif
 h->claimed=num;return 0;}
int mulib_usb_host_release(mulib_usb_host *h,uint8_t num){if(!h||h->claimed!=num)return MULIB_USB_INVALID;
#if defined(__linux__)
 unsigned i=num;if(ioctl(h->fd,USBDEVFS_RELEASEINTERFACE,&i)<0)return mulib_usbh_errno_(h);
#endif
 h->claimed=-1;return 0;}
int mulib_usb_host_alt(mulib_usb_host *h,uint8_t num,uint8_t alt){if(!h||h->claimed!=num)return MULIB_USB_INVALID;
#if defined(__linux__)
 struct usbdevfs_setinterface q;q.interface=num;q.altsetting=alt;return ioctl(h->fd,USBDEVFS_SETINTERFACE,&q)<0?mulib_usbh_errno_(h):0;
#elif defined(_WIN32)
 return h->alt(h->iface,alt)?0:mulib_usbh_winerr_(h,GetLastError());
#else
 (void)alt;return MULIB_USB_UNSUPPORTED;
#endif
}
mulib_usb_transport mulib_usb_host_transport(mulib_usb_host *h){mulib_usb_transport t;memset(&t,0,sizeof t);
#if defined(__linux__) || defined(_WIN32)
 if(h){t.ctx=h;t.control=mulib_usbh_ctl_;t.transfer=mulib_usbh_xfer_;t.clear_halt=mulib_usbh_clear_;}
#else
 (void)h;
#endif
 return t;}
unsigned long mulib_usb_host_error(const mulib_usb_host *h){return h?h->error:0;}
#ifdef __cplusplus
}
#endif
#endif
