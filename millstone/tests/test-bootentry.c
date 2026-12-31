#include "mulib-bootentry.h"
#include <assert.h>
int main(void) {
char s[128];assert(mulib_bootentry("Stone","/vmlinuz","/initrd","quiet",s,sizeof s)&&strstr(s,"options quiet"));
return 0;
}
