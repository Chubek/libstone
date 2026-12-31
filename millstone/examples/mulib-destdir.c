#include "mulib-destdir.h"
#include <assert.h>
int main(void) {
char b[64];assert(mulib_destdir("/tmp/stage","/usr/bin/x",b,sizeof b)&&!strcmp(b,"/tmp/stage/usr/bin/x"));
return 0;
}
