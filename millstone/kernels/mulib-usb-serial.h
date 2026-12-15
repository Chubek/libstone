/* Native serial-port transport for USB CDC and USB-to-UART devices. MIT. */
#ifndef MULIB_USB_SERIAL_H
#define MULIB_USB_SERIAL_H
#include "mulib-usb.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_usb_serial mulib_usb_serial;
/* 8N1, no flow control. UTF-8 path, e.g. /dev/ttyACM0 or \\.\COM3. */
int mulib_usb_serial_open(mulib_usb_serial **out,const char *path,unsigned baud);
void mulib_usb_serial_close(mulib_usb_serial *s);
/* Partial I/O permitted. Timeout is milliseconds per call; 0 means nonblocking
 * on POSIX and immediate return for reads on Windows; Windows writes require ms>0. */
int mulib_usb_serial_read(mulib_usb_serial *s,void *buf,size_t n,unsigned ms,size_t *actual);
int mulib_usb_serial_write(mulib_usb_serial *s,const void *buf,size_t n,unsigned ms,size_t *actual);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_USB_SERIAL) && !defined(MULIB_USB_SERIAL_IMPLEMENTED)
#define MULIB_USB_SERIAL_IMPLEMENTED
#include <stdlib.h>
#include <limits.h>
#include <string.h>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__unix__) || defined(__APPLE__)
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <termios.h>
#include <poll.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
struct mulib_usb_serial {
#if defined(_WIN32)
 HANDLE file; DCB previous; COMMTIMEOUTS old_timeouts;
#elif defined(__unix__) || defined(__APPLE__)
 int fd; struct termios previous;
#else
 int unused;
#endif
};
#if !defined(_WIN32) && (defined(__unix__) || defined(__APPLE__))
static int mulib_usbs_speed_(unsigned b,speed_t *v){switch(b){case 9600:*v=B9600;break;case 19200:*v=B19200;break;case 38400:*v=B38400;break;case 57600:*v=B57600;break;case 115200:*v=B115200;break;
#ifdef B230400
case 230400:*v=B230400;break;
#endif
#ifdef B460800
case 460800:*v=B460800;break;
#endif
 default:return MULIB_USB_UNSUPPORTED;}return 0;}
static int mulib_usbs_errno_(void){switch(errno){case EACCES:case EPERM:return MULIB_USB_ACCESS;case ENOENT:case ENODEV:case ENXIO:return MULIB_USB_GONE;case EAGAIN:case EINTR:return MULIB_USB_BUSY;case EBUSY:return MULIB_USB_BUSY;default:return MULIB_USB_IO;}}
#elif defined(_WIN32)
static int mulib_usbs_win_(DWORD e){switch(e){case ERROR_ACCESS_DENIED:return MULIB_USB_ACCESS;case ERROR_FILE_NOT_FOUND:case ERROR_DEVICE_NOT_CONNECTED:return MULIB_USB_GONE;case ERROR_SEM_TIMEOUT:case ERROR_TIMEOUT:return MULIB_USB_TIMEOUT;case ERROR_SHARING_VIOLATION:return MULIB_USB_BUSY;default:return MULIB_USB_IO;}}
#endif
int mulib_usb_serial_open(mulib_usb_serial **out,const char *path,unsigned baud){if(!out)return MULIB_USB_INVALID;*out=NULL;if(!path||!*path||!baud)return MULIB_USB_INVALID;
#if defined(_WIN32) || defined(__unix__) || defined(__APPLE__)
 mulib_usb_serial *s=(mulib_usb_serial*)calloc(1,sizeof *s);if(!s)return MULIB_USB_NOSPACE;
#if defined(_WIN32)
 int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,NULL,0);if(count<=0){free(s);return MULIB_USB_INVALID;}wchar_t *w=(wchar_t*)calloc((size_t)count,sizeof *w);if(!w){free(s);return MULIB_USB_NOSPACE;}if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,w,count)){free(w);free(s);return MULIB_USB_INVALID;}s->file=CreateFileW(w,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_EXISTING,0,NULL);free(w);if(s->file==INVALID_HANDLE_VALUE){int rc=mulib_usbs_win_(GetLastError());free(s);return rc;}s->previous.DCBlength=sizeof(DCB);if(!GetCommState(s->file,&s->previous)||!GetCommTimeouts(s->file,&s->old_timeouts)){int rc=mulib_usbs_win_(GetLastError());CloseHandle(s->file);free(s);return rc;}DCB d=s->previous;d.BaudRate=baud;d.ByteSize=8;d.Parity=NOPARITY;d.StopBits=ONESTOPBIT;d.fBinary=1;d.fParity=0;d.fOutxCtsFlow=0;d.fOutxDsrFlow=0;d.fDtrControl=DTR_CONTROL_ENABLE;d.fDsrSensitivity=0;d.fTXContinueOnXoff=1;d.fOutX=0;d.fInX=0;d.fErrorChar=0;d.fNull=0;d.fRtsControl=RTS_CONTROL_ENABLE;d.fAbortOnError=0;if(!SetCommState(s->file,&d)){int rc=mulib_usbs_win_(GetLastError());mulib_usb_serial_close(s);return rc;}
#else
 speed_t speed;int rc=mulib_usbs_speed_(baud,&speed);if(rc){free(s);return rc;}int flags=O_RDWR|O_NOCTTY|O_NONBLOCK;
#ifdef O_CLOEXEC
 flags|=O_CLOEXEC;
#endif
 s->fd=open(path,flags);if(s->fd<0){rc=mulib_usbs_errno_();free(s);return rc;}if(fcntl(s->fd,F_SETFD,FD_CLOEXEC)<0||tcgetattr(s->fd,&s->previous)<0){rc=mulib_usbs_errno_();close(s->fd);free(s);return rc;}struct termios d=s->previous;d.c_iflag=0;d.c_oflag=0;d.c_lflag=0;d.c_cflag&=~(CSIZE|PARENB|CSTOPB);
#ifdef CRTSCTS
 d.c_cflag&=~CRTSCTS;
#endif
#ifdef CCTS_OFLOW
 d.c_cflag&=~CCTS_OFLOW;
#endif
#ifdef CRTS_IFLOW
 d.c_cflag&=~CRTS_IFLOW;
#endif
 d.c_cflag|=CS8|CLOCAL|CREAD;d.c_cc[VMIN]=0;d.c_cc[VTIME]=0;if(cfsetispeed(&d,speed)<0||cfsetospeed(&d,speed)<0||tcsetattr(s->fd,TCSANOW,&d)<0){rc=mulib_usbs_errno_();mulib_usb_serial_close(s);return rc;}
#endif
 *out=s;return 0;
#else
 return MULIB_USB_UNSUPPORTED;
#endif
}
void mulib_usb_serial_close(mulib_usb_serial *s){if(!s)return;
#if defined(_WIN32)
 SetCommState(s->file,&s->previous);SetCommTimeouts(s->file,&s->old_timeouts);CloseHandle(s->file);
#elif defined(__unix__) || defined(__APPLE__)
 tcsetattr(s->fd,TCSANOW,&s->previous);close(s->fd);
#endif
 free(s);}
static int mulib_usbs_io_(mulib_usb_serial *s,void *buf,size_t n,unsigned ms,size_t *actual,int wr){if(actual)*actual=0;if(!s||!actual||(n&&!buf)||n>INT_MAX||ms>INT_MAX)return MULIB_USB_INVALID;if(!n)return 0;
#if defined(_WIN32)
 if(wr&&!ms)return MULIB_USB_INVALID;COMMTIMEOUTS t;memset(&t,0,sizeof t);t.ReadIntervalTimeout=MAXDWORD;t.ReadTotalTimeoutMultiplier=ms?MAXDWORD:0;t.ReadTotalTimeoutConstant=ms;t.WriteTotalTimeoutConstant=ms?ms:1;if(!SetCommTimeouts(s->file,&t))return mulib_usbs_win_(GetLastError());DWORD got=0;BOOL ok=wr?WriteFile(s->file,buf,(DWORD)n,&got,NULL):ReadFile(s->file,buf,(DWORD)n,&got,NULL);if(!ok)return mulib_usbs_win_(GetLastError());*actual=got;return got?0:MULIB_USB_TIMEOUT;
#elif defined(__unix__) || defined(__APPLE__)
 struct pollfd p;p.fd=s->fd;p.events=(short)(wr?POLLOUT:POLLIN);p.revents=0;int r=poll(&p,1,(int)ms);if(r<0)return mulib_usbs_errno_();if(!r)return MULIB_USB_TIMEOUT;if(!(p.revents&p.events))return (p.revents&POLLHUP)?MULIB_USB_GONE:MULIB_USB_IO;ssize_t got=wr?write(s->fd,buf,n):read(s->fd,buf,n);if(got<0)return mulib_usbs_errno_();*actual=(size_t)got;return got?0:(p.revents&POLLHUP)?MULIB_USB_GONE:MULIB_USB_TIMEOUT;
#else
 (void)ms;(void)wr;return MULIB_USB_UNSUPPORTED;
#endif
}
int mulib_usb_serial_read(mulib_usb_serial *s,void *buf,size_t n,unsigned ms,size_t *actual){return mulib_usbs_io_(s,buf,n,ms,actual,0);}
int mulib_usb_serial_write(mulib_usb_serial *s,const void *buf,size_t n,unsigned ms,size_t *actual){return mulib_usbs_io_(s,(void*)buf,n,ms,actual,1);}
#ifdef __cplusplus
}
#endif
#endif
