#include "mulib-initramfs-firmware.h"
#include <assert.h>
int main(void) {
const char *a[]={"x/fw.bin"},*b[]={"other","x/fw.bin"};size_t k;assert(mulib_initramfs_firmware(a,1,b,2,&k)&&k==1);
return 0;
}
