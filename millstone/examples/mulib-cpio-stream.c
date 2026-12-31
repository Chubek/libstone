#include "mulib-cpio-stream.h"
#include <assert.h>
int main(void) {
mulib_cpio_stream_meta m={0};assert(!mulib_cpio_stream_entry(0,0,"init",m,0,0));
return 0;
}
