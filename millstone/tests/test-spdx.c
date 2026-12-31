#include "mulib-spdx.h"
#include <assert.h>
int main(void) {
assert(mulib_spdx("GPL-2.0-only"));assert(!mulib_spdx("MIT OR BSD"));
return 0;
}
