#include "mulib-initramfs-stream.h"
#include <assert.h>
int main(void) {
mulib_cpio_stream_meta m={0};assert(!mulib_initramfs_stream(0,0,"../x",m,0,0));
return 0;
}
