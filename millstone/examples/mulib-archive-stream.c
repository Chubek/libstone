#include "mulib-archive-stream.h"
#include <assert.h>
int main(void) {
mulib_archive_stream_stream s={0};assert(!mulib_archive_stream_write(&s,"x",1));
return 0;
}
