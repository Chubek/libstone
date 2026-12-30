#define MULIB_IMPL_CANOPEN
#include "mulib-canopen.h"
#include <assert.h>
int main(void) {
uint8_t d[]={1,2},p[8],o[4];size_t n;assert(mulib_canopen_download(0x1234,2,d,2,p)&&p[0]==0x2b&&p[1]==0x34);p[0]=0x4b;assert(mulib_canopen_upload_reply(p,0x1234,2,o,&n)&&n==2&&o[1]==2);
return 0;
}
