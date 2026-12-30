#define MULIB_IMPL_EPC
#include "mulib-epc.h"
#include <assert.h>
int main(void) {
uint8_t b[2];size_t n;char s[5];assert(mulib_epc_decode("30ff",4,b,2,&n)&&n==2&&b[1]==255);assert(mulib_epc_encode(b,n,s,5)&&!strcmp(s,"30FF"));
return 0;
}
