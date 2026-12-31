#include "mulib-archive-detect.h"
#include <assert.h>
int main(void) {
assert(mulib_archive_detect((const unsigned char*)"070701",6)==1);
return 0;
}
