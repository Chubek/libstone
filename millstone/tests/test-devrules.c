#include "mulib-devrules.h"
#include <assert.h>
int main(void) {
assert(mulib_devrules("add","pci:x","add","pci:*"));assert(!mulib_devrules("remove","pci:x","add","pci:*"));
return 0;
}
