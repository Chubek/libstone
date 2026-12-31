#include "mulib-initramfs-concat.h"
#include <assert.h>
int main(void) {
mulib_distro_view a={(const unsigned char*)"a",1};assert(!mulib_initramfs_concat(0,0,&a,1));
return 0;
}
