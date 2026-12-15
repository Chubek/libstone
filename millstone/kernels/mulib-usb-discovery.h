/* Native USB device-path enumeration (Linux usbfs / Windows SetupAPI). MIT. */
#ifndef MULIB_USB_DISCOVERY_H
#define MULIB_USB_DISCOVERY_H
#include "mulib-usb.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint32_t a;uint16_t b,c;uint8_t d[8];} mulib_usb_guid;
/* Callback receives a borrowed UTF-8 path, returns nonzero to continue or zero
 * to stop successfully. Linux ignores guid; Windows requires a device-interface
 * class GUID registered by the target driver (not a USB class code). */
typedef int (*mulib_usb_discovery_fn)(void *ctx,const char *path);
int mulib_usb_discover(const mulib_usb_guid *guid,mulib_usb_discovery_fn visit,void *ctx,size_t *count);
int mulib_usb_guid_parse(const char *text,mulib_usb_guid *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_USB_DISCOVERY) && !defined(MULIB_USB_DISCOVERY_IMPLEMENTED)
#define MULIB_USB_DISCOVERY_IMPLEMENTED
#include <string.h>
#include <stdlib.h>
#if defined(__linux__)
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <setupapi.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
static int mulib_usbd_hex_(char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;}
int mulib_usb_guid_parse(const char *text,mulib_usb_guid *out){if(!text||!out)return MULIB_USB_INVALID;size_t n=strlen(text);if(n==38&&text[0]=='{'&&text[37]=='}'){text++;n-=2;}if(n!=36)return MULIB_USB_INVALID;uint8_t bytes[16];unsigned k=0;int high=-1;for(size_t i=0;i<n;i++){if(i==8||i==13||i==18||i==23){if(text[i]!='-')return MULIB_USB_INVALID;continue;}int v=mulib_usbd_hex_(text[i]);if(v<0)return MULIB_USB_INVALID;if(high<0)high=v;else{bytes[k++]=(uint8_t)((high<<4)|v);high=-1;}}mulib_usb_guid g;g.a=((uint32_t)bytes[0]<<24)|((uint32_t)bytes[1]<<16)|((uint32_t)bytes[2]<<8)|bytes[3];g.b=(uint16_t)((bytes[4]<<8)|bytes[5]);g.c=(uint16_t)((bytes[6]<<8)|bytes[7]);memcpy(g.d,bytes+8,8);*out=g;return 0;}
#if defined(__linux__)
static int mulib_usbd_node_(const char *s){return strlen(s)==3&&s[0]>='0'&&s[0]<='9'&&s[1]>='0'&&s[1]<='9'&&s[2]>='0'&&s[2]<='9';}
#endif
int mulib_usb_discover(const mulib_usb_guid *guid,mulib_usb_discovery_fn visit,void *ctx,size_t *count){if(count)*count=0;if(!visit||!count)return MULIB_USB_INVALID;
#if defined(__linux__)
 (void)guid;DIR *root=opendir("/dev/bus/usb");if(!root)return errno==ENOENT?0:(errno==EACCES?MULIB_USB_ACCESS:MULIB_USB_IO);int rc=0,stop=0;while(!stop){errno=0;struct dirent *bus=readdir(root);if(!bus){if(errno)rc=MULIB_USB_IO;break;}if(!mulib_usbd_node_(bus->d_name))continue;char path[32];snprintf(path,sizeof path,"/dev/bus/usb/%.3s",bus->d_name);DIR *dir=opendir(path);if(!dir){if(errno==ENOENT)continue;rc=errno==EACCES?MULIB_USB_ACCESS:MULIB_USB_IO;break;}while(!stop){errno=0;struct dirent *node=readdir(dir);if(!node){if(errno)rc=MULIB_USB_IO;break;}if(!mulib_usbd_node_(node->d_name))continue;char full[40];snprintf(full,sizeof full,"%s/%.3s",path,node->d_name);++*count;if(!visit(ctx,full))stop=1;}closedir(dir);if(rc)break;}closedir(root);return rc;
#elif defined(_WIN32)
 if(!guid)return MULIB_USB_INVALID;GUID g;g.Data1=guid->a;g.Data2=guid->b;g.Data3=guid->c;memcpy(g.Data4,guid->d,8);HMODULE lib=LoadLibraryExW(L"setupapi.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);if(!lib)return MULIB_USB_UNSUPPORTED;
 HDEVINFO (WINAPI *get)(const GUID *,PCWSTR,HWND,DWORD)=NULL;
 BOOL (WINAPI *enumerate)(HDEVINFO,PSP_DEVINFO_DATA,const GUID *,DWORD,PSP_DEVICE_INTERFACE_DATA)=NULL;
 BOOL (WINAPI *detail)(HDEVINFO,PSP_DEVICE_INTERFACE_DATA,PSP_DEVICE_INTERFACE_DETAIL_DATA_W,DWORD,PDWORD,PSP_DEVINFO_DATA)=NULL;
 BOOL (WINAPI *destroy)(HDEVINFO)=NULL;
#define MULIB_USBD_LOAD(f,n) do{FARPROC p=GetProcAddress(lib,n);if(!p||sizeof p!=sizeof f){FreeLibrary(lib);return MULIB_USB_UNSUPPORTED;}memcpy(&f,&p,sizeof p);}while(0)
 MULIB_USBD_LOAD(get,"SetupDiGetClassDevsW");MULIB_USBD_LOAD(enumerate,"SetupDiEnumDeviceInterfaces");MULIB_USBD_LOAD(detail,"SetupDiGetDeviceInterfaceDetailW");MULIB_USBD_LOAD(destroy,"SetupDiDestroyDeviceInfoList");
#undef MULIB_USBD_LOAD
 HDEVINFO set=get(&g,NULL,NULL,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);if(set==INVALID_HANDLE_VALUE){FreeLibrary(lib);return MULIB_USB_IO;}int rc=0;for(DWORD i=0;;i++){SP_DEVICE_INTERFACE_DATA d;memset(&d,0,sizeof d);d.cbSize=sizeof d;if(!enumerate(set,NULL,&g,i,&d)){if(GetLastError()!=ERROR_NO_MORE_ITEMS)rc=MULIB_USB_IO;break;}DWORD bytes=0;BOOL ok=detail(set,&d,NULL,0,&bytes,NULL);if(ok||GetLastError()!=ERROR_INSUFFICIENT_BUFFER||bytes<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)){rc=MULIB_USB_IO;break;}PSP_DEVICE_INTERFACE_DETAIL_DATA_W buf=(PSP_DEVICE_INTERFACE_DETAIL_DATA_W)calloc(1,bytes);if(!buf){rc=MULIB_USB_NOSPACE;break;}buf->cbSize=sizeof *buf;if(!detail(set,&d,buf,bytes,NULL,NULL)){free(buf);rc=MULIB_USB_IO;break;}int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,buf->DevicePath,-1,NULL,0,NULL,NULL);if(n<=0){free(buf);rc=MULIB_USB_IO;break;}char *p=(char*)malloc((size_t)n);if(!p){free(buf);rc=MULIB_USB_NOSPACE;break;}int converted=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,buf->DevicePath,-1,p,n,NULL,NULL);free(buf);if(!converted){free(p);rc=MULIB_USB_IO;break;}++*count;int more=visit(ctx,p);free(p);if(!more)break;if(i==MAXDWORD){rc=MULIB_USB_NOSPACE;break;}}destroy(set);FreeLibrary(lib);return rc;
#else
 (void)guid;(void)ctx;return MULIB_USB_UNSUPPORTED;
#endif
}
#ifdef __cplusplus
}
#endif
#endif
