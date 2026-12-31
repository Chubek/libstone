#include "mulib-cpio-legacy.h"
#include <assert.h>
int main(void) {
char h[76];memset(h,'0',sizeof h);memcpy(h,"070707",6);h[64]='2';h[75]='3';uint64_t a,b;assert(mulib_cpio_legacy(h,76,&a,&b)&&a==2&&b==3);
return 0;
}
