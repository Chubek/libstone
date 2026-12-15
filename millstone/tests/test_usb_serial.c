#if !defined(_WIN32)
#define _XOPEN_SOURCE 600
#endif
#define MULIB_IMPL_USB
#define MULIB_IMPL_USB_SERIAL
#include "mulib-usb-serial.h"
#include <assert.h>
#if defined(__linux__) || defined(__APPLE__) || defined(__FreeBSD__)
#include <fcntl.h>
#include <unistd.h>
#endif
int main(void){mulib_usb_serial *s=NULL;assert(mulib_usb_serial_open(&s,NULL,9600)==MULIB_USB_INVALID&&!s);
#if defined(__linux__) || defined(__APPLE__) || defined(__FreeBSD__)
int fd=posix_openpt(O_RDWR|O_NOCTTY);assert(fd>=0);assert(!grantpt(fd)&&!unlockpt(fd));char *path=ptsname(fd);assert(path);assert(!mulib_usb_serial_open(&s,path,115200));char b[8];size_t n;assert(mulib_usb_serial_read(s,b,8,5,&n)==MULIB_USB_TIMEOUT);assert(write(fd,"abc",3)==3);assert(!mulib_usb_serial_read(s,b,8,100,&n)&&n==3&&!memcmp(b,"abc",3));assert(!mulib_usb_serial_write(s,"xyz",3,100,&n)&&n==3);assert(read(fd,b,3)==3&&!memcmp(b,"xyz",3));mulib_usb_serial_close(s);close(fd);
#endif
return 0;}
