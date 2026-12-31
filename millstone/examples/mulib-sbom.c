#include "mulib-sbom.h"
#include <assert.h>
int main(void) {
assert(!mulib_sbom(0,0,"base","1","MIT"));
return 0;
}
