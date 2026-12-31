#include "mulib-servicegraph.h"
#include <assert.h>
int main(void) {
mulib_distro_edge e[]={{0,1},{1,2}};size_t o[3],s[3];assert(mulib_servicegraph(3,e,2,o,s)&&o[2]==2);e[1].to=0;assert(!mulib_servicegraph(3,e,2,o,s));
return 0;
}
