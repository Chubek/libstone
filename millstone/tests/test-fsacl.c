#include "mulib-fsacl.h"
#include <assert.h>
int main(void) {
assert(mulib_fsacl(7,6,0,4,0,1,4));assert(!mulib_fsacl(7,6,0,4,0,1,2));
return 0;
}
