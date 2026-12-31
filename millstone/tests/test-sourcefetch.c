#include "mulib-sourcefetch.h"
#include <assert.h>
int main(void) {
unsigned char d[32]={0};assert(mulib_sourcefetch("https://example.test/a",5,d));assert(!mulib_sourcefetch("http://x",5,d));
return 0;
}
