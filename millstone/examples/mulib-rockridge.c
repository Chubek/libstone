#include "mulib-rockridge.h"
#include <assert.h>
int main(void) {
unsigned char b[]={'N','M',5,1,0};char s[3];mulib_distro_view v;assert(mulib_rockridge(b,5,s,&v)&&!strcmp(s,"NM")&&v.n==1);
return 0;
}
