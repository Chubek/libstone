#include "mulib-tmpfiles.h"
#include <assert.h>
int main(void) {
assert(mulib_tmpfiles("/run/foo",0755));assert(!mulib_tmpfiles("/run/../etc",0755));
return 0;
}
