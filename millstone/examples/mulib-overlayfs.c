#include "mulib-overlayfs.h"
#include <assert.h>
int main(void) {
char b[128];assert(mulib_overlayfs("/a","/b","/c",b,128)&&strstr(b,"upperdir=/b"));
return 0;
}
