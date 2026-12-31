#include "mulib-mbr.h"
#include <assert.h>
int main(void) {
unsigned char p[512]={0};mulib_mbr_entry e={0x80,0x83,2048,4096},o;assert(mulib_mbr_write(p,512,0,e)&&mulib_mbr_read(p,512,0,&o)&&o.start==2048);
return 0;
}
