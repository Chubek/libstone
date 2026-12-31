#include "mulib-modalias.h"
#include <assert.h>
int main(void) {
assert(mulib_modalias("pci:v0000*","pci:v00001234"));assert(!mulib_modalias("usb:*","pci:x"));
return 0;
}
