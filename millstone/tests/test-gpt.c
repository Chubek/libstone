#include "mulib-gpt.h"
#include <assert.h>
int main(void) {
unsigned char h[92]={0},e[128]={0};memcpy(h,"EFI PART",8);h[12]=92;h[80]=1;h[84]=128;mulib_distro_putle(h+88,mulib_distro_crc32(e,128),4);mulib_distro_putle(h+16,mulib_distro_crc32(h,92),4);assert(mulib_gpt(h,92,e,128));e[0]=1;assert(!mulib_gpt(h,92,e,128));
return 0;
}
