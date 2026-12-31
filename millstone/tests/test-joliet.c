#include "mulib-joliet.h"
#include <assert.h>
int main(void) {
unsigned char b[8];size_t n;assert(mulib_joliet("file",4,b,8,&n)&&n==8&&b[1]=='f');
return 0;
}
