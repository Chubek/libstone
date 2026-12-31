#include "mulib-lz4.h"
#include <assert.h>
int main(void) {
unsigned char b[32],o[32];size_t n,m;assert(mulib_lz4_literal((const unsigned char*)"hello",5,b,32,&n)&&mulib_lz4_decode(b,n,o,32,&m)&&m==5&&!memcmp(o,"hello",5));assert(!mulib_lz4_decode(b,n,o,4,&m));
return 0;
}
