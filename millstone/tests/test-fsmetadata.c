#include "mulib-fsmetadata.h"
#include <assert.h>
int main(void) {
assert(mulib_fsmetadata(0100755,100,1));assert(!mulib_fsmetadata(0040755,1,1));
return 0;
}
