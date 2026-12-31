#include "mulib-rpm.h"
#include <assert.h>
int main(void) {
unsigned char p[112]={0};memcpy(p,"\xed\xab\xee\xdb",4);memcpy(p+96,"\x8e\xad\xe8\x01",4);size_t n;assert(mulib_rpm(p,112,&n)&&n==112);
return 0;
}
