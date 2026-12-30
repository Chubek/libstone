#define MULIB_IMPL_GLN
#include "mulib-gln.h"
#include <assert.h>
int main(void) {
assert(mulib_gln_valid("4006381333931",13));assert(!mulib_gln_valid("x",1));
return 0;
}
