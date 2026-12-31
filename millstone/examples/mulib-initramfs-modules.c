#include "mulib-initramfs-modules.h"
#include <assert.h>
int main(void) {
mulib_distro_edge e[]={{0,1},{1,2}};size_t r[]={0};uint8_t m[4];assert(mulib_initramfs_modules(4,e,2,r,1,m)&&m[2]&&!m[3]);
return 0;
}
